#ifndef IMGUI_DISABLE

#include "imsearch.h"
#include "imsearch_internal.h"
#include "imgui.h"
#include "imgui_internal.h"

#include <cstring>
#include <iterator>
#include <memory>

namespace ImSearch
{
	static void BringResultUpToDate(ImSearch::Result& result);

	static void AssignInitialScores(const Input& input, ReusableBuffers& buffers);
	static void PropagateScoreToChildren(const Input& input, ReusableBuffers& buffers);
	static void PropagateScoreToParents(const Input& input, ReusableBuffers& buffers);

	static void GenerateDisplayOrder(const Input& input, ReusableBuffers& buffers, Output& output);
	static void AppendToDisplayOrder(const Input& input, ReusableBuffers& buffers, float cutoffStrength, IndexT startInIndicesBuffer, IndexT endInIndicesBuffer, Output& output);

	static void FindStringToAppendOnAutoComplete(const Input& input, Output& output);

	// Excludes '##' and anything after it, like ImGui labels
	static StrView GetDisplayedText(StrView text);

	static bool IsTokenChar(char c);

	// LongestCommonSubsequence handles strings up to this length, one bit per character
	static constexpr IndexT sMaxBitParallelLen = 64;
	static void AddCharMasks(StrView s, std::uint64_t* charMasks);
	static void ClearCharMasks(StrView s, std::uint64_t* charMasks);
	static IndexT LongestCommonSubsequence(IndexT s1Len, StrView s2, const std::uint64_t* charMasks);

	static void DisplayToUser(ImSearch::LocalContext& context, const ImSearch::Result& result);

	static bool DoDrawnGlyphsMatch(
		const ImDrawList& drawList,
		int lhsVtxIdx,
		int rhsVtxIdx,
		int length);

	static void HighlightSubstrings(StrView textToHighlight,
		ImDrawList* drawList,
		int startVtxIdx,
		int endVtxIdx);

	static void HighlightSubstrings(StrView textToHighlight, ImGuiWindow* window);

	static bool AreEntriesEqual(const Input& lhs, const Input& rhs);
	static bool IsScoringConfigEqual(const Input& lhs, const Input& rhs);

	static ImSearch::ImSearchContext* sContext{};
}

//-----------------------------------------------------------------------------
// [SECTION] Definitions from imsearch.h
//-----------------------------------------------------------------------------

ImSearchStyle::ImSearchStyle()
{
	Colors[ImSearchCol_TextHighlighted] = { 0.0f, 0.0f, 0.0f, 1.0f };
	Colors[ImSearchCol_TextHighlightedBg] = { 1.0f, 1.0f, 0.0f, 1.0f };
}

ImSearch::ImSearchContext* ImSearch::CreateContext()
{
	ImSearchContext* ctx = IM_NEW(ImSearchContext)();
	if (sContext == nullptr)
	{
		SetCurrentContext(ctx);
	}
	return ctx;
}

void ImSearch::DestroyContext(ImSearchContext* ctx)
{
	if (ctx == nullptr)
	{
		ctx = sContext;
	}

	IM_ASSERT(ctx != nullptr);
	IM_ASSERT(ctx->CutoffStack.empty() && "There were more calls to PushCutoffStrength than to PopCutoffStrength");
	IM_ASSERT(ctx->ScorersStack.empty() && "There were more calls to PushScorer than to PopScorer");

	if (sContext == ctx)
	{
		SetCurrentContext(nullptr);
	}
	IM_DELETE(ctx);
}

ImSearch::ImSearchContext* ImSearch::GetCurrentContext()
{
	return sContext;
}

void ImSearch::SetCurrentContext(ImSearchContext* ctx)
{
	sContext = ctx;
}

bool ImSearch::BeginSearch(ImSearchFlags flags)
{
	const ImGuiID imId = ImGui::GetID("Search");
	ImGui::PushID(static_cast<int>(imId));

	ImSearchContext& context = GetImSearchContext();
	LocalContext& localContext = context.Contexts[imId];
	context.ContextStack.emplace(localContext);

	localContext.HasSubmitted = false;
	localContext.IsCollectingAllSubmissions = !localContext.Input.UserQuery.empty() || (flags & ImSearchFlags_UseClipper);
	localContext.Flags = flags;

	return true;
}

bool ImSearch::SearchBar(const char* hint, ImSearchBarFlags flags)
{
	IM_ASSERT(!((flags & ImSearchBarFlags_FocusOnAppear) && (flags & ImSearchBarFlags_NoFocusOnAppear)) && "Pass either ImSearchBarFlags_FocusOnAppear or ImSearchBarFlags_NoFocusOnAppear, not both");
	IM_ASSERT(!((flags & ImSearchBarFlags_ClearOnAppear) && (flags & ImSearchBarFlags_NoClearOnAppear)) && "Pass either ImSearchBarFlags_ClearOnAppear or ImSearchBarFlags_NoClearOnAppear, not both");

	LocalContext& context = GetLocalContext();
	ImGuiContext& imContext = *ImGui::GetCurrentContext();

	if ((imContext.NextItemData.HasFlags & ImGuiNextItemDataFlags_HasWidth) == 0)
	{
		ImGui::SetNextItemWidth(-FLT_MIN);
	}
	ImGui::SetNextItemShortcut(ImGuiMod_Ctrl | ImGuiKey_F);

	std::string& userQuery = context.Input.UserQuery;

	if (ImGui::IsWindowAppearing())
	{
		// Popups, combos and menus are usually opened to search or pick something
		const bool isInPopup = (ImGui::GetCurrentWindow()->RootWindow->Flags & ImGuiWindowFlags_Popup) != 0;

		if ((flags & ImSearchBarFlags_FocusOnAppear) || (isInPopup && (flags & ImSearchBarFlags_NoFocusOnAppear) == 0))
		{
			ImGui::SetKeyboardFocusHere();
		}

		if ((flags & ImSearchBarFlags_ClearOnAppear) || (isInPopup && (flags & ImSearchBarFlags_NoClearOnAppear) == 0))
		{
			userQuery.clear();
		}
	}

	const ImGuiID searchBarId = ImGui::GetID("##SearchBar");

	// When the user navigates back to the search bar with the arrow keys,
	// let them continue typing, like they would after pressing tab.
	if (imContext.NavJustMovedToId == searchBarId
		&& imContext.ActiveId != searchBarId
		&& !ImGui::IsWindowAppearing())
	{
		ImGui::ActivateItemByID(searchBarId);
		imContext.NavNextActivateFlags |= ImGuiActivateFlags_PreferInput | ImGuiActivateFlags_TryToPreserveState;
	}

	// Only take the tab key when there is something to autocomplete,
	// otherwise tab should move the focus to the next item, as usual.
	const StrView tokenToComplete = GetLastToken(userQuery);
	const bool canAutoComplete = tokenToComplete.size() != 0
		&& GetStringNeededToCompletePartial(tokenToComplete, context.Result.Output.PreviewText).size() != 0;

	const float clearButtonSize = ImGui::GetFrameHeight();
	const float fullWidth = ImGui::CalcItemWidth();
	const bool showClearButton = !userQuery.empty() && fullWidth > clearButtonSize * 2.0f;

	const ImVec2 frameMin = ImGui::GetCursorScreenPos();
	const ImRect frameRect{ frameMin, { frameMin.x + fullWidth, frameMin.y + clearButtonSize } };

	if (showClearButton)
	{
		ImGui::RenderFrame(frameRect.Min, frameRect.Max, ImGui::GetColorU32(ImGuiCol_FrameBg), true, ImGui::GetStyle().FrameRounding);

		ImGui::SetNextItemWidth(fullWidth - clearButtonSize);
		ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32_BLACK_TRANS);
		ImGui::PushStyleColor(ImGuiCol_NavCursor, IM_COL32_BLACK_TRANS);
		ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
	}

	bool wasChangedByUser = ImGui::InputTextWithHint("##SearchBar",
		hint,
		const_cast<char*>(userQuery.c_str()),
		userQuery.capacity() + 1,
		ImGuiInputTextFlags_CallbackResize | (canAutoComplete ? ImGuiInputTextFlags_CallbackCompletion : 0),
		+[](ImGuiInputTextCallbackData* data) -> int
		{
			LocalContext* capturedContext = static_cast<LocalContext*>(data->UserData);
			std::string& capturedQuery = capturedContext->Input.UserQuery;

			if (data->EventFlag == ImGuiInputTextFlags_CallbackResize)
			{
				// Resize string callback
				// If for some reason we refuse the new length (BufTextLen) and/or capacity (BufSize) we need to set them back to what we want.
				IM_ASSERT(data->Buf == capturedQuery.c_str());
				capturedQuery.resize(static_cast<size_t>(data->BufTextLen));
				data->Buf = const_cast<char*>(capturedQuery.c_str());
			}
			if (data->EventFlag == ImGuiInputTextFlags_CallbackCompletion)
			{
				const std::string& newLastToken = capturedContext->Result.Output.PreviewText;

				if (newLastToken.empty())
				{
					return 0;
				}

				const StrView oldLastToken = GetLastToken(capturedQuery);

				if (oldLastToken.size() == 0)
				{
					return 0;
				}

				const IndexT startOfLastToken = static_cast<IndexT>(oldLastToken.data() - capturedQuery.data());

				data->DeleteChars(static_cast<int>(startOfLastToken), static_cast<int>(capturedQuery.size()) - static_cast<int>(startOfLastToken));
				data->InsertChars(static_cast<int>(startOfLastToken), newLastToken.c_str(), newLastToken.c_str() + newLastToken.size());
			}
			return 0;
		},
		&context);

	if (showClearButton)
	{
		ImGui::PopStyleVar();
		ImGui::PopStyleColor(2);

		// Draw the navigation cursor around the whole frame, including the clear button
		ImGui::RenderNavCursor(frameRect, searchBarId);
	}

	// Some logic for drawing the search icon
	const ImVec2 hintSize = ImGui::CalcTextSize(hint);
	ImRect availRect{ ImGui::GetItemRectMin(), ImGui::GetItemRectMax() };
	availRect.Min.x += hintSize.x + ImGui::GetStyle().FramePadding.x * 2.0f;
	availRect.Max.x = std::max(availRect.Min.x, availRect.Max.x);

	const float barHalfHeight = availRect.GetHeight() * .5f;
	const ImVec2 iconCentre = { availRect.Max.x - barHalfHeight, (availRect.Min.y + availRect.Max.y) * 0.5f };

	const float lensRadius = barHalfHeight * .5f;
	const ImVec2 lensCentre = { iconCentre.x - barHalfHeight * .2f, iconCentre.y - barHalfHeight * .2f };

	const float handleLength = barHalfHeight * .4f;
	static constexpr float halfSqrt2 = 0.707106781187f;

	const ImVec2 handleTopLeft = { lensCentre.x + lensRadius * halfSqrt2, lensCentre.y + lensRadius * halfSqrt2 };
	const ImVec2 handleBottomRight = { handleTopLeft.x + handleLength, handleTopLeft.y + handleLength };

	const ImVec2 iconTopLeft{ lensCentre.x - lensRadius, lensCentre.y - lensRadius };
	const ImRect iconRect{ iconTopLeft, handleBottomRight };

	ImDrawList* drawList = ImGui::GetWindowDrawList();
	const ImU32 disabledTextCol = ImGui::GetColorU32(ImGuiCol_TextDisabled);

	if (!showClearButton
		&& availRect.Contains(iconRect))
	{
		drawList->AddCircle(lensCentre, lensRadius, disabledTextCol);
		drawList->AddLine(handleTopLeft, handleBottomRight, disabledTextCol);
	}

	if (!userQuery.empty()
		&& ImGui::IsItemFocused())
	{
		// If the preview text was not set by us,
		// it may not 'complete' what has currently
		// been typed. Check if this is the case.
		const StrView lastToken = GetLastToken(userQuery);

		if (lastToken.size() != 0)
		{
			StrView previewToDisplay = GetStringNeededToCompletePartial(lastToken, context.Result.Output.PreviewText);

			if (previewToDisplay.size() > 0)
			{
				ImVec2 completePreviewPos = ImGui::GetItemRectMin();
				completePreviewPos.x += ImGui::CalcTextSize(userQuery.c_str(), userQuery.c_str() + userQuery.size()).x;

				completePreviewPos.x += ImGui::GetStyle().FramePadding.x;
				completePreviewPos.y += ImGui::GetStyle().FramePadding.y;

				drawList->AddText(completePreviewPos, disabledTextCol, previewToDisplay.begin(), previewToDisplay.end());
			}
		}
	}

	if (showClearButton)
	{
		// Users may call IsItemHovered and the like after SearchBar, those should be about the text input.
		// Only the rect is widened, so hovering the clear button doesn't count as hovering the search bar.
		ImGuiLastItemData searchBarItem = imContext.LastItemData;
		searchBarItem.Rect.Max.x = frameRect.Max.x;

		ImGui::SameLine(0.0f, 0.0f);
		if (ImGui::InvisibleButton("##Clear", { clearButtonSize, clearButtonSize }))
		{
			userQuery.clear();
			wasChangedByUser = true;
		}
		ImGui::SetItemTooltip("Clear");

		const bool isHovered = ImGui::IsItemHovered();

		const ImVec2 crossCentre = imContext.LastItemData.Rect.GetCenter();
		const float crossHalfSize = clearButtonSize * 0.2f;

		if (isHovered)
		{
			const ImU32 bgCol = ImGui::GetColorU32(ImGui::IsItemActive() ? ImGuiCol_ButtonActive : ImGuiCol_ButtonHovered);
			drawList->AddCircleFilled(crossCentre, clearButtonSize * 0.4f, bgCol);
		}

		const ImU32 crossCol = ImGui::GetColorU32(isHovered ? ImGuiCol_Text : ImGuiCol_TextDisabled);

		drawList->AddLine({ crossCentre.x - crossHalfSize, crossCentre.y - crossHalfSize }, { crossCentre.x + crossHalfSize, crossCentre.y + crossHalfSize }, crossCol);
		drawList->AddLine({ crossCentre.x + crossHalfSize, crossCentre.y - crossHalfSize }, { crossCentre.x - crossHalfSize, crossCentre.y + crossHalfSize }, crossCol);

		imContext.LastItemData = searchBarItem;
	}

	return wasChangedByUser;
}

void ImSearch::Submit()
{
	LocalContext& context = GetLocalContext();
	// (Note that ImSearchListClipper calls Submit for you)
	IM_ASSERT(!context.HasSubmitted && "Submit was already called for this search.");
	Result& lastValidResult = context.Result;

	context.Input.CutoffStrength = GetCutoffStrength();

	ImSearchScorerBase& scorer = GetScorer();

	// Assumes the compiler put the vtable at the start of the struct
	// This should work even if RTTI is disabled
	const void* scorerBytes = &scorer;
	std::memcpy(&context.Input.ScorerVTable, scorerBytes, sizeof(void*));

	context.Input.ScorerConfigHash = scorer.GetConfigurationHash();

	const bool entriesChanged = !AreEntriesEqual(lastValidResult.Input, context.Input);
	const bool scoringConfigChanged = !IsScoringConfigEqual(lastValidResult.Input, context.Input);
	const bool switchedFromOrToSearching = lastValidResult.Input.UserQuery.empty() != context.Input.UserQuery.empty();

	if (entriesChanged || scoringConfigChanged)
	{
		lastValidResult.Input = context.Input;
		BringResultUpToDate(lastValidResult);
	}

	if (entriesChanged || switchedFromOrToSearching)
	{
		// Don't clip the first frame after the entries change, or after we start or stop searching.
		// The order of the entries may have changed, and the open/closed state is separate for
		// searching and not searching, so we have to figure out which entries are closed again.
		// Only entries with children can hide rows, so lists without children can still be clipped.
		const bool hasChildren = std::any_of(context.Input.Entries.begin(), context.Input.Entries.end(),
			[](const Searchable& entry) { return entry.IndexOfFirstChild != sNullIndex; });
		if (hasChildren)
		{
			context.Flags &= ~ImSearchFlags_UseClipper;
		}
		context.WasSeenAsClosed.clear();
		context.WasSeenAsClosed.resize(context.Input.Entries.size());
	}

	DisplayToUser(context, lastValidResult);

	context.HasSubmitted = true;
	context.Input.StringStorage.Clear();
	context.Input.Entries.clear();
	context.Input.Bonuses.clear();
	context.DisplayCallbacks.clear();
	context.CallbackStorage.Clear();
	IM_ASSERT(context.PushStackLevel == 0 && "There were more calls to PushSearchable than to PopSearchable");
}

void ImSearch::EndSearch()
{
	LocalContext& localContext = GetLocalContext();

	if (!localContext.HasSubmitted)
	{
		Submit();
	}

	ImGui::PopID();

	ImSearch::ImSearchContext& context = GetImSearchContext();
	context.ContextStack.pop();
}

bool ImSearch::Internal::PushSearchable(PushCallback* callback, const char* name)
{
	LocalContext& context = GetLocalContext();

	IM_ASSERT(name != nullptr);
	IM_ASSERT(!context.HasSubmitted && "Tried calling PushSearchable after EndSearch or Submit");

	if (!CanCollectSubmissions())
	{
		if (callback == nullptr)
		{
			return false;
		}

		// Invoke the callback immediately if the user
		// is not actively searching, for performance
		// and memory reasons.
		const bool pushResult = callback->Push(name);

		// We only expect a call to PopSearchable if the callback returned true.
		// So we only increment the depth if the callback returned true.
		if (pushResult)
		{
			context.PushStackLevel++;
		}

		return pushResult;
	}

	const IndexT currentIndex = static_cast<IndexT>(context.Input.Entries.size());

	context.Input.Entries.emplace_back();
	context.Input.StringStorage.Emplace(StrView{ name });

	context.DisplayCallbacks.emplace_back();

	// Note that callback is only null here if this is a synonym
	if (callback != nullptr)
	{
		context.DisplayCallbacks.back().PushIndex = context.CallbackStorage.Emplace(std::move(*callback));
	}
	else
	{
		Searchable& searchable = context.Input.Entries.back();
		searchable.IndexOfLastChild = Searchable::sSynonymFlag;
	}

	if (!context.PushStack.empty())
	{
		Searchable& searchable = context.Input.Entries.back();

		const IndexT parentIndex = context.PushStack.top();
		searchable.IndexOfParent = parentIndex;

		Searchable& parent = context.Input.Entries[parentIndex];

		if (parent.IndexOfFirstChild == sNullIndex)
		{
			parent.IndexOfFirstChild = currentIndex;
			parent.IndexOfLastChild = currentIndex;
		}
		else
		{
			const IndexT prevIndex = parent.IndexOfLastChild;
			parent.IndexOfLastChild = currentIndex;
			IM_ASSERT(prevIndex != sNullIndex);

			Searchable& prevSibling = context.Input.Entries[prevIndex];
			prevSibling.IndexOfNextSibling = currentIndex;
		}
	}

	context.PushStack.emplace(currentIndex);
	context.PushStackLevel++;
	return true;
}

void ImSearch::PopSearchable()
{
	Internal::PopSearchable(nullptr);
}

void ImSearch::PushCutoffStrength(float value)
{
	ImSearchContext& context = GetImSearchContext();
	context.CutoffStack.emplace(value);
}

void ImSearch::PopCutoffStrength()
{
	ImSearchContext& context = GetImSearchContext();

	IM_ASSERT(!context.CutoffStack.empty() && "Called PopCutoffStrength too many times!");
	context.CutoffStack.pop();
}

void ImSearch::Internal::PopSearchable(PopCallback* callback)
{
	LocalContext& context = GetLocalContext();

	context.PushStackLevel--;
	IM_ASSERT(context.PushStackLevel >= 0 && "Called PopSearchable too many times!");

	if (!CanCollectSubmissions())
	{
		if (callback != nullptr)
		{
			callback->Pop();
		}

		return;
	}

	const IndexT indexOfCurrentCategory = GetCurrentItem(context);

	if (callback != nullptr)
	{
		context.DisplayCallbacks[indexOfCurrentCategory].PopIndex = context.CallbackStorage.Emplace(std::move(*callback));
	}

	context.PushStack.pop();
}

void ImSearch::SetRelevancyBonus(float bonus)
{
	if (!CanCollectSubmissions())
	{
		return;
	}

	LocalContext& context = GetLocalContext();
	const IndexT indexOfCurrentCategory = GetCurrentItem(context);

	// Only grow; a parent can set its bonus after its children have set theirs
	if (context.Input.Bonuses.size() <= indexOfCurrentCategory)
	{
		context.Input.Bonuses.resize(indexOfCurrentCategory + 1);
	}
	context.Input.Bonuses[indexOfCurrentCategory] = bonus;
}

void ImSearch::AddSynonym(const char* synonym)
{
	// Ensure there is an active 'parent' item
	// to add the synonym to; no point in adding
	// synonyms at the root level, and if you did,
	// you did something wrong.
	LocalContext& context = GetLocalContext();

	IM_UNUSED(context);
	IM_ASSERT(context.PushStackLevel > 0 && "AddSynonym must be called between PushSearchable and PopSearchable. See imsearch_demo.cpp");

	if (!CanCollectSubmissions())
	{
		return;
	}

	if (Internal::PushSearchable(nullptr, synonym))
	{
		PopSearchable();
	}
}

void ImSearch::SetUserQuery(const char* query)
{
	LocalContext& context = GetLocalContext();
	context.Input.UserQuery = std::string{ query };
}

const char* ImSearch::GetUserQuery()
{
	LocalContext& context = GetLocalContext();
	return context.Input.UserQuery.c_str();
}

bool ImSearch::IsUserSearching()
{
	return !GetLocalContext().Input.UserQuery.empty();
}

ImSearchStyle& ImSearch::GetStyle()
{
	ImSearchContext& context = GetImSearchContext();
	return context.Style;
}

ImU32 ImSearch::GetColorU32(ImSearchCol idx, float alpha_mul)
{
	ImVec4 c = GetStyleColorVec4(idx);
	c.w *= ImGui::GetStyle().Alpha * alpha_mul;
	return ImGui::ColorConvertFloat4ToU32(c);
}

const ImVec4& ImSearch::GetStyleColorVec4(ImSearchCol idx)
{
	ImSearchStyle& style = GetStyle();
	return style.Colors[idx];
}

void ImSearch::PushStyleColor(ImSearchCol idx, ImU32 col)
{
	PushStyleColor(idx, ImGui::ColorConvertU32ToFloat4(col));
}

void ImSearch::PushStyleColor(ImSearchCol idx, const ImVec4& col)
{
	ImSearchContext& context = GetImSearchContext();

	ImGuiColorMod backup;
	backup.Col = static_cast<ImGuiCol>(idx);
	backup.BackupValue = context.Style.Colors[idx];
	context.ColorModifiers.push_back(backup);
	context.Style.Colors[idx] = col;
}

void ImSearch::PopStyleColor(int count)
{
	ImSearchContext& context = GetImSearchContext();
	IM_ASSERT_USER_ERROR(count <= context.ColorModifiers.size(), "You can't pop more modifiers than have been pushed!");
	while (count > 0)
	{
		ImGuiColorMod& backup = context.ColorModifiers.back();
		context.Style.Colors[backup.Col] = backup.BackupValue;
		context.ColorModifiers.pop_back();
		count--;
	}
}

void ImSearch::PushScorer(ImSearchScorerBase& scorer)
{
	ImSearchContext& context = GetImSearchContext();
	context.ScorersStack.push(std::ref(scorer));
}

void ImSearch::PopScorer(int count)
{
	ImSearchContext& context = GetImSearchContext();
	IM_ASSERT_USER_ERROR(count <= static_cast<int>(context.ScorersStack.size()), "You can't pop more scorers than have been pushed!");
	while (count > 0)
	{
		context.ScorersStack.pop();
		count--;
	}
}

void ImSearch::ImSearchListClipper::Begin(int items_count, float items_height)
{
	LocalContext& context = GetLocalContext();
	IM_ASSERT(!context.HasSubmitted && "ImSearchListClipper::Begin must be called before Submit");

	context.Flags |= ImSearchFlags_UseClipper;
	ItemsCount = items_count;
	DisplayStart = 0;
	DisplayEnd = 0;

	// If we are not searching, just use the regular behaviour
	if (!CanCollectSubmissions())
	{
		Clipper.Begin(items_count, items_height);
	}
}

void ImSearch::ImSearchListClipper::End()
{
	// Already ended. Like ImGuiListClipper, calling End again does nothing
	if (GetLocalContext().HasSubmitted)
	{
		return;
	}

	if (!CanCollectSubmissions())
	{
		Clipper.End();
	}

	Submit();
}

bool ImSearch::ImSearchListClipper::Step()
{
	bool result{};

	if (CanCollectSubmissions())
	{
		// Every callback is submitted if the user is searching, because we need to know the 'text'
		// But note that we do not call the callbacks for these items, so it's still a performance gain
		// to use a clipper

		// (DisplayEnd is 0 here the first time around)
		DisplayStart = DisplayEnd;
		DisplayEnd = ItemsCount;
		result = DisplayStart < DisplayEnd;
	}
	else
	{
		result = Clipper.Step();
		DisplayStart = Clipper.DisplayStart;
		DisplayEnd = Clipper.DisplayEnd;
	}

	if (!result)
	{
		End();
	}

	return result;
}

//-----------------------------------------------------------------------------
// [SECTION] Definitions from static functions
//-----------------------------------------------------------------------------

void ImSearch::BringResultUpToDate(Result& result)
{
	AssignInitialScores(result.Input, result.Buffers);
	PropagateScoreToChildren(result.Input, result.Buffers);
	PropagateScoreToParents(result.Input, result.Buffers);
	GenerateDisplayOrder(result.Input, result.Buffers, result.Output);
	FindStringToAppendOnAutoComplete(result.Input, result.Output);
}

void ImSearch::AssignInitialScores(const Input& input, ReusableBuffers& buffers)
{
	if (input.UserQuery.empty())
	{
		buffers.Scores.clear();
		buffers.Scores.resize(input.Entries.size(), 1.0f);
		return;
	}

	buffers.Scores.resize(input.Entries.size());

	ImSearchContext& context = GetImSearchContext();
	ImSearchScorerBase& scorer = context.ScorersStack.empty() ? context.DefaultScorer : context.ScorersStack.top().get();

	{
		ScoringBeginData beginData{};
		beginData.UserQuery = input.UserQuery.c_str();
		beginData.UserQueryLen = input.UserQuery.size();

		scorer.Begin(beginData);
	}

	for (IndexT i = 0; i < static_cast<IndexT>(input.Entries.size()); i++)
	{
		const StrView text = GetDisplayedText(input.StringStorage[i]);

		ScoringData scoreData{};
		scoreData.Text = text.data();
		scoreData.TextLen = text.size();

		float score = scorer.Score(scoreData);

		if (i < static_cast<IndexT>(input.Bonuses.size()))
		{
			score += input.Bonuses[i];
		}

		buffers.Scores[i] = score;
	}

	scorer.End();
}

void ImSearch::PropagateScoreToChildren(const Input& input, ReusableBuffers& buffers)
{
	// Each node can only be the child of ONE parent.
	// Children can only be submitted AFTER their parent.
	// When iterating over the nodes, we will always
	// encounter a parent before a child.
	for (IndexT parentIndex = 0; parentIndex < static_cast<IndexT>(input.Entries.size()); parentIndex++)
	{
		const Searchable& parent = input.Entries[parentIndex];
		const float parentScore = buffers.Scores[parentIndex];

		for (IndexT childIndex = parent.IndexOfFirstChild;
			childIndex != sNullIndex;
			childIndex = input.Entries[childIndex].IndexOfNextSibling)
		{
			float& childScore = buffers.Scores[childIndex];
			// Break ties in favour of children whose parent matches the query better
			childScore = std::min(std::max(childScore, parentScore) + std::min(childScore, parentScore) * 0.01f, 1.0f);
		}
	}
}

void ImSearch::PropagateScoreToParents(const Input& input, ReusableBuffers& buffers)
{
	// Children can only be submitted AFTER their parent.
	// When iterating over the entries in reverse, we will
	// always reach a node's child before the node itself.
	for (IndexT childIndex = static_cast<IndexT>(input.Entries.size()); childIndex-- > 0;)
	{
		const IndexT parentIndex = input.Entries[childIndex].IndexOfParent;

		if (parentIndex == sNullIndex)
		{
			continue;
		}

		const float childScore = buffers.Scores[childIndex];
		float& parentScore = buffers.Scores[parentIndex];
		parentScore = std::max(parentScore, childScore);
	}
}

void ImSearch::GenerateDisplayOrder(const Input& input, ReusableBuffers& buffers, Output& output)
{
	output.DisplayOrder.clear();
	buffers.TempIndices.clear();

	const float cutoffStrength = input.CutoffStrength;

	for (IndexT i = 0; i < static_cast<IndexT>(input.Entries.size()); i++)
	{
		if (input.Entries[i].IndexOfParent == sNullIndex
			&& buffers.Scores[i] >= cutoffStrength)
		{
			buffers.TempIndices.emplace_back(i);
		}
	}

	AppendToDisplayOrder(input,
		buffers,
		cutoffStrength,
		0,
		static_cast<IndexT>(buffers.TempIndices.size()),
		output);
}

void ImSearch::AppendToDisplayOrder(const Input& input,
	ReusableBuffers& buffers,
	float cutoffStrength,
	IndexT startInIndicesBuffer,
	IndexT endInIndicesBuffer,
	Output& output)
{
	std::stable_sort(buffers.TempIndices.begin() + startInIndicesBuffer,
		buffers.TempIndices.begin() + endInIndicesBuffer,
		[&](IndexT lhsIndex, IndexT rhsIndex) -> bool
		{
			const float lhsScore = buffers.Scores[lhsIndex];
			const float rhsScore = buffers.Scores[rhsIndex];

			return lhsScore > rhsScore;
		});

	for (IndexT indexInIndicesBuffer = startInIndicesBuffer; indexInIndicesBuffer < endInIndicesBuffer; indexInIndicesBuffer++)
	{
		IndexT searchableIndex = buffers.TempIndices[indexInIndicesBuffer];

		const Searchable& searchable = input.Entries[searchableIndex];
		if (searchable.IndexOfLastChild == Searchable::sSynonymFlag)
		{
			// Synonyms are invisible and have no children, skip
			continue;
		}

		const IndexT nextStartInIndicesBuffer = static_cast<IndexT>(buffers.TempIndices.size());
		output.DisplayOrder.emplace_back(searchableIndex);

		for (IndexT childIndex = searchable.IndexOfFirstChild;
			childIndex != sNullIndex;
			childIndex = input.Entries[childIndex].IndexOfNextSibling)
		{
			if (buffers.Scores[childIndex] >= cutoffStrength)
			{
				buffers.TempIndices.emplace_back(childIndex);
			}
		}

		const IndexT nextEndInIndicesBuffer = static_cast<IndexT>(buffers.TempIndices.size());

		AppendToDisplayOrder(input,
			buffers,
			cutoffStrength,
			nextStartInIndicesBuffer,
			nextEndInIndicesBuffer,
			output);

		output.DisplayOrder.emplace_back(searchableIndex | Output::sDisplayEndFlag);
	}
}

void ImSearch::FindStringToAppendOnAutoComplete(const Input& input, Output& output)
{
	output.PreviewText.clear();

	if (input.UserQuery.empty() || !IsTokenChar(input.UserQuery.back()))
	{
		return;
	}

	const StrView tokenToComplete = GetLastToken(input.UserQuery);

	if (tokenToComplete.size() == 0)
	{
		return;
	}

	for (const IndexT indexAndFlag : output.DisplayOrder)
	{
		if (Output::IsEnd(indexAndFlag))
		{
			continue;
		}

		const IndexT index = Output::GetIndex(indexAndFlag);
		const StrView text = GetDisplayedText(input.StringStorage[index]);
		IndexT offset = 0;
		for (StrView token = GetNextToken(text, offset); token.size() != 0; token = GetNextToken(text, offset))
		{
			if (GetStringNeededToCompletePartial(tokenToComplete, token).Len != 0)
			{
				output.PreviewText = { token.data(), token.size() };
				return;
			}
		}
	}
}

ImSearch::StrView ImSearch::GetDisplayedText(StrView text)
{
	const char* textEnd = ImGui::FindRenderedTextEnd(text.begin(), text.end());
	return { text.data(), static_cast<IndexT>(textEnd - text.data()) };
}

void ImSearch::DisplayToUser(LocalContext& context, const Result& result)
{
	if (!CanCollectSubmissions())
	{
		// Callbacks were invoked immediately, no work here
		return;
	}

	const std::string& userQuery = result.Input.UserQuery;
	const bool isSearching = !userQuery.empty();
	const std::vector<IndexT>& displayOrder = result.Output.DisplayOrder;
	std::vector<bool>& wasSeenAsClosed = context.WasSeenAsClosed;

	const auto findPop = [&displayOrder](IndexT idxOfPushInDisplayOrder) -> IndexT
	{
		IndexT endEntry = Output::GetIndex(displayOrder[idxOfPushInDisplayOrder]) | Output::sDisplayEndFlag;
		const auto end = std::find(displayOrder.begin() + idxOfPushInDisplayOrder + 1, displayOrder.end(), endEntry);
		IM_ASSERT(end != displayOrder.end());
		return static_cast<IndexT>(end - displayOrder.begin());
	};

	const auto pop = [&context](IndexT index) -> bool
	{
		const IndexT popIndex = context.DisplayCallbacks[index].PopIndex;
		if (popIndex == sNullIndex)
		{
			return false;
		}
		static_cast<Internal::PopCallback&>(context.CallbackStorage.GetCallback(popIndex)).Pop();
		return true;
	};

	const auto countVisibleRows = [&displayOrder, &wasSeenAsClosed, &findPop](IndexT beginIdxInDisplayOrder, IndexT endIdxInDisplayOrder)
	{
		int rows{};
		
		for (IndexT i = beginIdxInDisplayOrder; i < endIdxInDisplayOrder; i++)
		{
			if (Output::IsEnd(displayOrder[i]))
			{
				continue;
			}

			const IndexT index = Output::GetIndex(displayOrder[i]);

			rows++;

			if (wasSeenAsClosed[index])
			{
				i = findPop(i);
			}
		}

		return rows;
	};

	const bool hasSeparateSearchOpenState = isSearching && (context.Flags & ImSearchFlags_NoAutoOpenDuringSearch) == 0;
	if (hasSeparateSearchOpenState)
	{
		// Push a separate ID, so that the open/close state of nodes
		// can differ depending on whether we are searching or not
		ImGui::PushID(0xBadA55);
	}

	ImGuiListClipper imguiClipper{};
	const bool useClipper = context.Flags & ImSearchFlags_UseClipper;

	if (useClipper)
	{
		int numVisible = countVisibleRows(0, static_cast<IndexT>(displayOrder.size()));
		imguiClipper.Begin(numVisible);
	}

	const bool hasHighlighting = (context.Flags & ImSearchFlags_NoTextHighlighting) == 0;
	if (hasHighlighting)
	{
		BeginHighlightZone(userQuery.c_str());
	}

	IndexT i = 0;
	int clipperRow = 0;
	int popsLeftToDo = 0;

	// Without a clipper, everything is displayed in a single step
	while (useClipper ? imguiClipper.Step() : i != displayOrder.size())
	{
		const int displayStart = useClipper ? imguiClipper.DisplayStart : -1;
		const int displayEnd = useClipper ? imguiClipper.DisplayEnd : std::numeric_limits<int>::max();

		for (; i != displayOrder.size(); ++i)
		{
			const IndexT index = Output::GetIndex(displayOrder[i]);

			if (Output::IsEnd(displayOrder[i]))
			{
				popsLeftToDo -= pop(index);
				continue;
			}

			if (clipperRow < displayStart)
			{
				// Determine if any of our descendants would be visible, in which case we cannot clip this item
				const IndexT childrenEnd = findPop(i);
				const int numVisibleBecauseOfThisOne = countVisibleRows(i, childrenEnd);

				if (clipperRow + numVisibleBecauseOfThisOne <= displayStart)
				{
					// None of our descendants reach the visible range, skip all of them
					i = childrenEnd;
					clipperRow += numVisibleBecauseOfThisOne;
					continue;
				}
			}

			if (clipperRow <= displayStart)
			{
				// If less than: We are before the range provided by the clipper, so normally we could skip this: but we need to know how many children a tree node can potentially display to determine
				// if we need to display it (some of these children might be on screen, some might be open, some might closed, etc)
				// Since we are now displaying items above the visible area, we have to set the cursor position ourselves to ensure it actually gets clipped correctly
				// If equal to: We caught up. Reset the Y cursor, since we messed with the cursor on previous iterations
				imguiClipper.SeekCursorForItem(clipperRow);
			}

			if (hasSeparateSearchOpenState)
			{
				ImGui::SetNextItemOpen(true, ImGuiCond_Once);
			}

			Internal::PushCallback& pusher = static_cast<Internal::PushCallback&>(context.CallbackStorage.GetCallback(context.DisplayCallbacks[index].PushIndex));
			const bool pushResult = pusher.Push(result.Input.StringStorage[index].data());

			// The pop callback is only invoked if the push callback returned true
			popsLeftToDo += pushResult && context.DisplayCallbacks[index].PopIndex != sNullIndex;

			clipperRow++;
			wasSeenAsClosed[index] = !pushResult;

			if (!pushResult)
			{
				// The user start function was called, but returned false: the tree-node is not open
				// Skip this searchable's children to save time
				i = findPop(i);
			}

			if (clipperRow >= displayEnd)
			{
				// So we don't process it again
				++i;
				break;
			}
		}
	}

	// Invoke the pop callbacks of the ancestors of the last displayed item
	for (; i != displayOrder.size() && popsLeftToDo > 0; ++i)
	{
		if (Output::IsEnd(displayOrder[i]))
		{
			popsLeftToDo -= pop(Output::GetIndex(displayOrder[i]));
		}
		else
		{
			i = findPop(i);
		}
	}

	if (hasHighlighting)
	{
		EndHighlightZone();
	}

	if (useClipper)
	{
		imguiClipper.End();
	}

	if (hasSeparateSearchOpenState)
	{
		ImGui::PopID();
	}
}

bool ImSearch::DoDrawnGlyphsMatch(const ImDrawList& drawList,
	int lhsVtxIdx,
	int rhsVtxIdx,
	int length)
{
	for (int i = 0; i < length; i++)
	{
		const ImVec2 expectedCurr = drawList.VtxBuffer[lhsVtxIdx + i].uv;
		const ImVec2 actualCurr = drawList.VtxBuffer[rhsVtxIdx + i].uv;

		// use std::not_equal_to instead of != to silence -Wfloat-equal
		// warnings, for those that want to integrate this library
		// with a stricter codebase.
		if (std::not_equal_to<float>{}(expectedCurr.x, actualCurr.x)
			|| std::not_equal_to<float>{}(expectedCurr.y, actualCurr.y))
		{
			return false;
		}
	}

	return true;
}

//-----------------------------------------------------------------------------
// [SECTION] Definitions from imsearch_internal.h
//-----------------------------------------------------------------------------

ImSearch::CallbackStorage::~CallbackStorage()
{
	Clear();

	if (Data != nullptr)
	{
		ImGui::MemFree(Data);
	}
}

void ImSearch::CallbackStorage::Clear()
{
	for (IndexT i = 0; i < NumOfCallbacks(); i++)
	{
		Internal::CallbackBase& callback = GetCallback(i);
		callback.~CallbackBase();
	}

	Offsets.clear();
	Size = 0;
}

ImSearch::Internal::CallbackBase& ImSearch::CallbackStorage::GetCallback(IndexT index)
{
	size_t offset = Offsets[index];
	Internal::CallbackBase& callback = *reinterpret_cast<Internal::CallbackBase*>(static_cast<char*>(Data) + offset);
	return callback;
}

ImSearch::IndexT ImSearch::CallbackStorage::NumOfCallbacks() const
{
	return static_cast<IndexT>(Offsets.size());
}

ImSearch::IndexT ImSearch::CallbackStorage::Emplace(Internal::CallbackBase&& callback)
{
	int functorSize{};
	int functorAlignment{};
	callback.GetSizeAndAlignment(functorSize, functorAlignment);

	void* functorDest = static_cast<char*>(Data) + Size;
	size_t space = Capacity - Size;

	if (Data == nullptr
		|| std::align(functorAlignment, functorSize, functorDest, space) == nullptr)
	{
		size_t newCapacity = Capacity == 0 ? functorSize * 16 : Capacity * 2;
		GrowCapacity(newCapacity);
		return Emplace(std::move(callback));
	}

	IndexT ret = NumOfCallbacks();
	Offsets.push_back(static_cast<char*>(functorDest) - static_cast<char*>(Data));
	Size = Capacity - space + functorSize;
	std::move(callback).MoveTo(functorDest);
	return ret;
}

void ImSearch::CallbackStorage::GrowCapacity(size_t newCapacity)
{
	void* newData = ImGui::MemAlloc(newCapacity);
	IM_ASSERT(newData != nullptr);

	for (IndexT i = 0; i < NumOfCallbacks(); i++)
	{
		Internal::CallbackBase& callbackToMove = GetCallback(i);
		size_t offset = Offsets[i];
		void* callbackAddress = static_cast<char*>(newData) + offset;
		callbackToMove.MoveTo(callbackAddress);
		callbackToMove.~CallbackBase();
	}

	if (Data != nullptr)
	{
		ImGui::MemFree(Data);
	}

	Data = newData;

	Capacity = newCapacity;
}

void ImSearch::StringStorage::Emplace(StrView data)
{
	const size_t dataSize = data.size() + 1;

	if (EndIndices.empty())
	{
		EndIndices.push_back(dataSize);
	}
	else
	{
		EndIndices.push_back(EndIndices.back() + dataSize);
	}

	const size_t oldBufferSize = Buffer.size();
	const size_t newBufferSize = oldBufferSize + dataSize;

	Buffer.resize(newBufferSize);
	std::memcpy(Buffer.data() + oldBufferSize, data.data(), dataSize - 1);
}

ImSearch::StrView ImSearch::StringStorage::operator[](const IndexT index) const
{
	const size_t startIndex = index == 0 ? 0 : EndIndices[index - 1];
	const size_t endIndex = EndIndices[index];
	return { &Buffer[startIndex], static_cast<IndexT>(endIndex - startIndex - 1) };
}

void ImSearch::StringStorage::Clear()
{
	Buffer.clear();
	EndIndices.clear();
}

void ImSearch::StringStorage::PopBack()
{
	IM_ASSERT(NumOfStrings() > 0 && "PopBack called on an empty StringStorage");
	EndIndices.pop_back();
	Buffer.resize(EndIndices.empty() ? 0 : EndIndices.back());
}

bool ImSearch::StringStorage::operator==(const StringStorage& other) const
{
	// Early out if the size of either buffer does not match
	return EndIndices.size() == other.EndIndices.size()
		&& Buffer.size() == other.Buffer.size()
		&& EndIndices == other.EndIndices
		&& Buffer == other.Buffer;
}

bool ImSearch::operator==(const StrView& lhs, const StrView& rhs)
{
	return lhs.Len == rhs.Len
		&& ((lhs.Str == nullptr && rhs.Str == nullptr)
			|| memcmp(lhs.Str, rhs.Str, lhs.Len) == 0);
}

bool ImSearch::operator==(const Searchable& lhs, const Searchable& rhs)
{
	return lhs.IndexOfFirstChild == rhs.IndexOfFirstChild
		&& lhs.IndexOfLastChild == rhs.IndexOfLastChild
		&& lhs.IndexOfParent == rhs.IndexOfParent
		&& lhs.IndexOfNextSibling == rhs.IndexOfNextSibling;
}

bool ImSearch::operator==(const Input& lhs, const Input& rhs)
{
	return AreEntriesEqual(lhs, rhs) && IsScoringConfigEqual(lhs, rhs);
}

ImSearch::LocalContext& ImSearch::GetLocalContext()
{
	ImSearch::ImSearchContext& context = GetImSearchContext();
	IM_ASSERT(!context.ContextStack.empty() && "Not currently in between a ImSearch::BeginSearch and ImSearch::EndSearch");
	return context.ContextStack.top();
}

ImSearch::ImSearchContext& ImSearch::GetImSearchContext()
{
	ImSearch::ImSearchContext* context = ImSearch::GetCurrentContext();
	IM_ASSERT(sContext != nullptr && "An ImSearchContext has not been created, see ImSearch::CreateContext");
	return *context;
}

ImSearch::IndexT ImSearch::GetCurrentItem(ImSearch::LocalContext& context)
{
	IM_ASSERT(!context.PushStack.empty() && "No active object; can only be called after PushSearchable");
	IM_ASSERT(!context.HasSubmitted && "No active object; Submit (or EndSearch) has already been called");
	return context.PushStack.top();
}

bool ImSearch::CanCollectSubmissions()
{
	return GetLocalContext().IsCollectingAllSubmissions;
}

ImSearch::ImSearchScorerBase& ImSearch::GetScorer()
{
	ImSearchContext& context = GetImSearchContext();
	return context.ScorersStack.empty() ? context.DefaultScorer : context.ScorersStack.top().get();
}

float ImSearch::GetScore(size_t index)
{
	LocalContext& context = GetLocalContext();
	auto& scores = context.Result.Buffers.Scores;

	if (index >= scores.size())
	{
		return -1.0f;
	}

	return scores[index];
}

size_t ImSearch::GetDisplayOrderEntry(size_t index)
{
	LocalContext& context = GetLocalContext();
	auto& displayOrder = context.Result.Output.DisplayOrder;

	if (index >= displayOrder.size())
	{
		return std::numeric_limits<size_t>::max();
	}
	return displayOrder[index];
}

int ImSearch::GetNumMatchingItems()
{
	const LocalContext& context = GetLocalContext();
	// Divide by two, since every push has a matching pop
	return static_cast<int>(context.Result.Output.DisplayOrder.size() / 2);
}

float ImSearch::GetCutoffStrength()
{
	ImSearchContext& context = GetImSearchContext();
	return context.CutoffStack.empty() ? sDefaultCutoffStrength : context.CutoffStack.top();
}

void ImSearch::SetPreviewText(const char* preview)
{
	GetLocalContext().Result.Output.PreviewText = std::string{ preview };
}

const char* ImSearch::GetPreviewText()
{
	return GetLocalContext().Result.Output.PreviewText.c_str();
}

void ImSearch::BeginHighlightZone(const char* textToHighlight)
{
	ImSearchContext& context = GetImSearchContext();

	if (textToHighlight == nullptr)
	{
		textToHighlight = "";
	}

	context.HighlightZoneStrings.Emplace(textToHighlight);

	HighlightZoneData data{};
	data.DrawList = ImGui::GetWindowDrawList();
	data.NumVerticesToSkip = data.DrawList->VtxBuffer.size();
	data.NumChildWindowsToSkip = ImGui::GetCurrentWindow()->DC.ChildWindows.Size;
	context.HighlightZoneStack.push(data);
}

void ImSearch::EndHighlightZone()
{
	ImSearchContext& context = GetImSearchContext();
	IM_ASSERT(!context.HighlightZoneStack.empty() && "No matching BeginHighlightZone.");

	HighlightZoneData data = context.HighlightZoneStack.top();

	ImDrawList* drawList = ImGui::GetWindowDrawList();
	IM_ASSERT(data.DrawList == drawList && "Highlight zone was ended in a different window than it began in");

	StrView textToHighlight = context.HighlightZoneStrings[context.HighlightZoneStrings.NumOfStrings() - 1];

	// Tables draw each column with its own clip rect, so use the window's instead
	const ImRect& clipRect = ImGui::GetCurrentWindow()->InnerClipRect;
	drawList->PushClipRect(clipRect.Min, clipRect.Max);
	HighlightSubstrings(textToHighlight,
		drawList,
		data.NumVerticesToSkip,
		drawList->VtxBuffer.size());
	drawList->PopClipRect();

	ImVector<ImGuiWindow*>& ChildWindows = ImGui::GetCurrentWindow()->DC.ChildWindows;
	for (int i = data.NumChildWindowsToSkip; i < ChildWindows.size(); i++)
	{
		HighlightSubstrings(textToHighlight, ChildWindows[i]);
	}

	context.HighlightZoneStrings.PopBack();
	context.HighlightZoneStack.pop();
}

void ImSearch::HighlightSubstrings(StrView textToHighlight,
	ImDrawList* drawList,
	int startVtxIdx,
	int endVtxIdx)
{
	if (textToHighlight.size() == 0)
	{
		return;
	}

	const ImU32 textCol = ImSearch::GetColorU32(ImSearchCol_TextHighlighted);
	const ImU32 textBgCol = ImSearch::GetColorU32(ImSearchCol_TextHighlightedBg);

	struct DrawnGlyph
	{
		DrawnGlyph(ImDrawList& l, char character)
		{
			VtxIdxStart = l.VtxBuffer.size();

			// We just use this to figure out where this glyph falls in the font texture.
			// make it invisible and zero-area right away so it doesn't actually get rendered
			{
				const ImVec2 clipMin = l.GetClipRectMin();
				const int vtxStart = l.VtxBuffer.size();

				l.AddText(clipMin, IM_COL32_WHITE, &character, &character + 1);

				for (int vtxIdx = vtxStart; vtxIdx < l.VtxBuffer.size(); vtxIdx++)
				{
					l.VtxBuffer[vtxIdx].col = 0;
					l.VtxBuffer[vtxIdx].pos = clipMin;
				}
			}

			VtxIdxEnd = l.VtxBuffer.size();
		}
		int VtxIdxStart{};
		int VtxIdxEnd{};
	};
	ImVector<DrawnGlyph> glyphs{};

	for (const char ch : textToHighlight)
	{
		const char lower = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
		const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));

		glyphs.push_back(DrawnGlyph{ *drawList, lower });

		// Reuse the lowercase glyph for caseless characters, e.g. digits
		glyphs.push_back(lower == upper ? glyphs.back() : DrawnGlyph{ *drawList, upper });
	}

	for (int matchStart = startVtxIdx; matchStart < endVtxIdx; matchStart++)
	{
		int matchEnd = matchStart;

		for (int chIdx = 0; chIdx < static_cast<int>(textToHighlight.size()); chIdx++)
		{
			bool anyGlyphMatching = false;

			for (int i = 0; i < 2; i++)
			{
				const DrawnGlyph& glyph = glyphs[(chIdx * 2) + i];
				const int glyphLength = glyph.VtxIdxEnd - glyph.VtxIdxStart;

				const int nextMatchEnd = matchEnd + glyphLength;

				if (nextMatchEnd <= endVtxIdx
					&& DoDrawnGlyphsMatch(
						*drawList,
						glyph.VtxIdxStart,
						matchEnd,
						glyphLength))
				{
					matchEnd = nextMatchEnd;
					anyGlyphMatching = true;
					break;
				}
			}

			if (!anyGlyphMatching)
			{
				matchEnd = matchStart;
				break;
			}
		}

		if (matchStart == matchEnd)
		{
			continue;
		}

		ImRect bounds{ FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX };

		for (int vtxIdx = matchStart; vtxIdx < matchEnd; vtxIdx++)
		{
			ImDrawVert& vert = drawList->VtxBuffer[vtxIdx];
			vert.col = textCol;
			bounds.Add(vert.pos);
		}

		const ImVec2 padding = ImGui::GetStyle().FramePadding;
		bounds.Expand(ImVec2{ padding.x * .5f, padding.y * .5f });

		drawList->AddRectFilled(bounds.Min, bounds.Max, textBgCol);

		// Draw the glyphs again on top of the background, as quads like ImFont::RenderText
		const int numQuads = (matchEnd - matchStart) / 4;
		drawList->PrimReserve(numQuads * 6, 0);

		for (int quad = 0; quad < numQuads; quad++)
		{
			const ImDrawIdx idx = static_cast<ImDrawIdx>(matchStart + quad * 4 - static_cast<int>(drawList->_CmdHeader.VtxOffset));
			drawList->PrimWriteIdx(idx);
			drawList->PrimWriteIdx(static_cast<ImDrawIdx>(idx + 1));
			drawList->PrimWriteIdx(static_cast<ImDrawIdx>(idx + 2));
			drawList->PrimWriteIdx(idx);
			drawList->PrimWriteIdx(static_cast<ImDrawIdx>(idx + 2));
			drawList->PrimWriteIdx(static_cast<ImDrawIdx>(idx + 3));
		}
	}
}

void ImSearch::HighlightSubstrings( StrView textToHighlight, ImGuiWindow* window )
{
	window->DrawList->PushClipRect(window->InnerClipRect.Min, window->InnerClipRect.Max);
	HighlightSubstrings(textToHighlight, window->DrawList, 0, window->DrawList->VtxBuffer.size());
	window->DrawList->PopClipRect();

	for (ImGuiWindow* child : window->DC.ChildWindows)
	{
		HighlightSubstrings(textToHighlight, child);
	}
}

bool ImSearch::AreEntriesEqual( const Input& lhs, const Input& rhs )
{
	return lhs.Entries == rhs.Entries
		&& lhs.StringStorage == rhs.StringStorage;
}

bool ImSearch::IsScoringConfigEqual( const Input& lhs, const Input& rhs )
{
	return lhs.UserQuery == rhs.UserQuery
		&& lhs.Bonuses == rhs.Bonuses
		&& lhs.ScorerVTable == rhs.ScorerVTable
		&& lhs.ScorerConfigHash == rhs.ScorerConfigHash
		&& std::equal_to<float>{}(lhs.CutoffStrength, rhs.CutoffStrength); // Avoids -Wfloat-equal warning
}

void ImSearch::ImFuzzyScorer::Begin(const ScoringBeginData& beginData)
{
	UserQuery = { beginData.UserQuery, static_cast<IndexT>(beginData.UserQueryLen) };
	TokenizedUserQueryIdx = GetMemoizedTokenisedStringIndex(UserQuery);
}

float ImSearch::ImFuzzyScorer::Score(const ScoringData& scoringData)
{
	StrView text = { scoringData.Text, static_cast<IndexT>(scoringData.TextLen) };
	StrView tokenizedText = StringBuffer[GetMemoizedTokenisedStringIndex(text)];

	StrView tokenizedUserQuery = StringBuffer[TokenizedUserQueryIdx];

	return WeightedRatio(UserQuery,
		tokenizedUserQuery,
		text,
		tokenizedText,
		LevenshteinBuffers);
}

ImSearch::IndexT ImSearch::ImFuzzyScorer::GetMemoizedTokenisedStringIndex(StrView original)
{
	ImU64 hash = 14695981039346656037ULL;
	for (char c : original)
	{
		hash ^= static_cast<unsigned char>(c);
		hash *= 1099511628211ULL;
	}

	auto it = StringHashToTokenizedStringIdx.find(hash);

	if (it == StringHashToTokenizedStringIdx.end())
	{
		IndexT idx = MakeTokenisedString(original, StringBuffer);
		// Note we only check the hash, we don't store the original string.
		// This leads to incorrect behaviour if there is a hash collision, but
		// is incredibly rare to happen in practice: 
		// (1 in 3.7 billion chance at 100k entries, 1 in 37 million at 1M entries)
		// This could lead to scoring being slightly wrong 
		it = StringHashToTokenizedStringIdx.emplace(hash, idx).first;
	}

	return it->second;
}

bool ImSearch::IsTokenChar(char c)
{
	return std::isalnum(static_cast<unsigned char>(c)) != 0;
}

ImSearch::StrView ImSearch::GetLastToken(StrView s)
{
	using ReverseIt = std::reverse_iterator<const char*>;
	const ReverseIt tokenEnd = std::find_if(ReverseIt(s.end()), ReverseIt(s.begin()), IsTokenChar);
	const ReverseIt tokenStart = std::find_if_not(tokenEnd, ReverseIt(s.begin()), IsTokenChar);
	return { tokenStart.base(), static_cast<IndexT>(tokenEnd.base() - tokenStart.base()) };
}

ImSearch::StrView ImSearch::GetNextToken(StrView s, IndexT& offset)
{
	const char* tokenStart = std::find_if(s.begin() + offset, s.end(), IsTokenChar);
	const char* tokenEnd = std::find_if_not(tokenStart, s.end(), IsTokenChar);
	offset = static_cast<IndexT>(tokenEnd - s.begin());
	return { tokenStart, static_cast<IndexT>(tokenEnd - tokenStart) };
}

ImSearch::StrView ImSearch::GetStringNeededToCompletePartial(StrView partial, StrView complete)
{
	if (complete.size() <= partial.size())
	{
		return {};
	}

	if (ImStrnicmp(complete.data(), partial.data(), partial.size()) != 0)
	{
		return {};
	}

	return { complete.data() + partial.size(), complete.size() - partial.size() };
}

ImSearch::IndexT ImSearch::MakeTokenisedString(StrView original, StringStorage& storage)
{
	// This function doesn't have the best readability, but it avoids heap allocating as much as possible. Sorry dear reader!

	const auto getMutableStrFromBuffer = [&storage](IndexT index) { return const_cast<char*>(storage[index].data()); };

	// Reserve the space for the result. The tokenised string is never
	// longer than the original, so the original always fits. We shrink
	// it to the actual size at the end.
	const IndexT resultIndex = storage.NumOfStrings();
	storage.Emplace(original);

	// Put the tokens above the result in the storage
	IndexT offset = 0;
	for (StrView originalToken = GetNextToken(original, offset); originalToken.size() != 0; originalToken = GetNextToken(original, offset))
	{
		const IndexT tokenIdx = storage.NumOfStrings();
		storage.Emplace(originalToken);

		char* token = getMutableStrFromBuffer(tokenIdx);
		std::transform(token, token + originalToken.size(), token,
			[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	}
	const IndexT endTokenIndex = storage.NumOfStrings();

	// Sort the tokens. To avoid allocating, we temporarily
	// append the token indices to endIndices and sort those.
	for (IndexT tokenIndex = resultIndex + 1; tokenIndex < endTokenIndex; tokenIndex++)
	{
		storage.EndIndices.push_back(tokenIndex);
	}

	const auto sortedTokensBegin = storage.EndIndices.begin() + endTokenIndex;
	const auto sortedTokensEnd = storage.EndIndices.end();
	std::sort(sortedTokensBegin, sortedTokensEnd,
		[&](size_t lhs, size_t rhs)
		{
			const StrView lhsToken = storage[static_cast<IndexT>(lhs)];
			const StrView rhsToken = storage[static_cast<IndexT>(rhs)];
			return std::lexicographical_compare(lhsToken.begin(), lhsToken.end(), rhsToken.begin(), rhsToken.end());
		});

	// Join the sorted tokens in the reserved space
	char* result = getMutableStrFromBuffer(resultIndex);
	for (auto it = sortedTokensBegin; it != sortedTokensEnd; ++it)
	{
		if (it != sortedTokensBegin)
		{
			*result++ = ' ';
		}

		const StrView token = storage[static_cast<IndexT>(*it)];
		std::memcpy(result, token.data(), token.size());
		result += token.size();
	}

	// Shrink the result to its actual size, and the storage
	// so we don't store the temporary tokens anymore
	*result = '\0';
	const size_t resultEnd = static_cast<size_t>(result - storage.Buffer.data()) + 1;
	storage.EndIndices[resultIndex] = resultEnd;
	storage.EndIndices.resize(resultIndex + 1);
	storage.Buffer.resize(resultEnd);

	return resultIndex;
}

// Sets, for each character in s, the bits of where it occurs in s.
// charMasks must be all zero beforehand. Call ClearCharMasks with the
// same string when done, so charMasks is all zero for the next call.
void ImSearch::AddCharMasks(StrView s, std::uint64_t* charMasks)
{
	for (IndexT i = 0; i < s.Len; i++)
	{
		charMasks[static_cast<unsigned char>(ImToUpper(s.Str[i]))] |= static_cast<std::uint64_t>(1) << i;
	}
}

void ImSearch::ClearCharMasks(StrView s, std::uint64_t* charMasks)
{
	for (IndexT i = 0; i < s.Len; i++)
	{
		charMasks[static_cast<unsigned char>(ImToUpper(s.Str[i]))] = 0;
	}
}

// Returns the length of the longest common subsequence of s1 and s2, ignoring case.
// charMasks must hold the masks of s1, see AddCharMasks.
// This is the bit-parallel algorithm by Allison and Dix (1986), as formulated by
// Hyyro (2004), which takes a handful of operations per character of s2,
// instead of one step per pair of characters.
ImSearch::IndexT ImSearch::LongestCommonSubsequence(IndexT s1Len, StrView s2, const std::uint64_t* charMasks)
{
	// The zero bits in the lowest s1Len bits mark where the longest
	// common subsequence so far gains a character
	std::uint64_t notInSubsequence = ~static_cast<std::uint64_t>(0);
	for (IndexT i = 0; i < s2.Len; i++)
	{
		const std::uint64_t matches = notInSubsequence & charMasks[static_cast<unsigned char>(ImToUpper(s2.Str[i]))];
		notInSubsequence = (notInSubsequence + matches) | (notInSubsequence - matches);
	}

	std::uint64_t inSubsequence = ~notInSubsequence;
	if (s1Len < sMaxBitParallelLen)
	{
		inSubsequence &= (static_cast<std::uint64_t>(1) << s1Len) - 1;
	}

	IndexT subsequenceLen = 0;
	while (inSubsequence != 0)
	{
		inSubsequence &= inSubsequence - 1;
		subsequenceLen++;
	}
	return subsequenceLen;
}

// This file has been altered to better fit ImSearch.
// The original can be found here https://github.com/Tmplt/python-Levenshtein/blob/master/Levenshtein.c
ImSearch::IndexT ImSearch::LevenshteinDistance(
	StrView s1,
	StrView s2,
	LevenshteinBuffers& buffers)
{
	IndexT i;
	IndexT* row;  /* we only need to keep one row of costs */
	IndexT* end;

	/* strip common prefix */
	while (s1.Len > 0
		&& s2.Len > 0
		&& ImToUpper(*s1.Str) == ImToUpper(*s2.Str))
	{
		s1.Len--;
		s2.Len--;
		s1.Str++;
		s2.Str++;
	}

	/* strip common suffix */
	while (s1.Len > 0 && s2.Len > 0 && ImToUpper(s1.Str[s1.Len - 1]) == ImToUpper(s2.Str[s2.Len - 1]))
	{
		s1.Len--;
		s2.Len--;
	}

	/* catch trivial cases */
	if (s1.Len == 0)
	{
		return s2.Len;
	}
	if (s2.Len == 0)
	{
		return s1.Len;
	}

	/* make the inner cycle (i.e. s2.Str) the longer one */
	if (s1.Len > s2.Len)
	{
		ImSwap(s1, s2);
	}
	/* check s1.Len == 1 separately */
	if (s1.Len == 1)
	{
		const char c = ImToUpper(*s1.Str);
		const bool isInS2 = std::find_if(s2.begin(), s2.end(), [c](char c2) { return ImToUpper(c2) == c; }) != s2.end();
		return s2.Len + 1 - 2 * isInS2;
	}

	// This distance only counts insertions and deletions, so it equals
	// s1.Len + s2.Len - 2 * (length of the longest common subsequence).
	if (s1.Len <= sMaxBitParallelLen)
	{
		AddCharMasks(s1, buffers.CharMasks);
		const IndexT subsequenceLen = LongestCommonSubsequence(s1.Len, s2, buffers.CharMasks);
		ClearCharMasks(s1, buffers.CharMasks);
		return s1.Len + s2.Len - 2 * subsequenceLen;
	}

	s1.Len++;
	s2.Len++;

	/* initialize first row */
	buffers.Rows.resize(s2.Len);
	row = buffers.Rows.data();
	end = row + s2.Len - 1;
	for (i = 0; i < s2.Len; i++)
	{
		row[i] = i;
	}

	/* go through the matrix and compute the costs.  yes, this is an extremely
	 * obfuscated version, but also extremely memory-conservative and relatively
	 * fast.  */
	for (i = 1; i < s1.Len; i++)
	{
		IndexT* p = row + 1;
		const char char1 = ImToUpper(s1.Str[i - 1]);
		const char* char2p = s2.Str;
		IndexT D = i;
		IndexT x = i;
		while (p <= end)
		{
			if (char1 == ImToUpper(*(char2p++)))
			{
				x = --D;
			}
			else
			{
				x++;
			}
			D = *p;
			D++;
			if (x > D)
			{
				x = D;
			}
			*(p++) = x;
		}
	}

	return *end;
}

float ImSearch::Ratio(StrView s1,
	StrView s2,
	LevenshteinBuffers& buffers)
{
	const IndexT distance = LevenshteinDistance(s1,
		s2,
		buffers);
	const float ratio = 1.0f - static_cast<float>(distance) / static_cast<float>(s1.size() + s2.size());
	return ratio;
}

float ImSearch::PartialRatio(StrView shorter,
	StrView longer,
	LevenshteinBuffers& buffers)
{
	if (shorter.size() == 0
		|| longer.size() == 0)
	{
		return 0.0f;
	}

	if (shorter.size() > longer.size())
	{
		std::swap(shorter, longer);
	}

	// The ratio only depends on the distance, so we look for the smallest distance
	// between shorter and a window of the same size into longer.
	IndexT minDistance = 2 * shorter.size();
	if (shorter.size() <= sMaxBitParallelLen)
	{
		// The same as calling LevenshteinDistance for each window,
		// but it only sets up the masks for shorter once.
		AddCharMasks(shorter, buffers.CharMasks);
		const IndexT lastWindow = longer.size() - shorter.size();
		for (IndexT i = 0; i <= lastWindow && minDistance != 0; i++)
		{
			// If the window starts with a character that isn't in shorter,
			// the next window shares everything else and can only be better.
			if (i != lastWindow
				&& buffers.CharMasks[static_cast<unsigned char>(ImToUpper(longer[i]))] == 0)
			{
				continue;
			}

			const IndexT subsequenceLen = LongestCommonSubsequence(shorter.size(), { &longer[i], shorter.size() }, buffers.CharMasks);
			minDistance = std::min(minDistance, 2 * (shorter.size() - subsequenceLen));
		}
		ClearCharMasks(shorter, buffers.CharMasks);
	}
	else
	{
		for (IndexT i = 0; i <= longer.size() - shorter.size() && minDistance != 0; i++)
		{
			minDistance = std::min(minDistance, LevenshteinDistance(shorter, { &longer[i], shorter.size() }, buffers));
		}
	}
	return 1.0f - static_cast<float>(minDistance) / static_cast<float>(2 * shorter.size());
}

float ImSearch::TokenPartialRatio(StrView s1Tokenised,
	StrView s2Tokenised,
	LevenshteinBuffers& buffers)
{
	float totalRatio = 0.0f;
	IndexT totalSize = 0;
	IndexT offset = 0;
	for (StrView token = GetNextToken(s1Tokenised, offset); token.size() != 0; token = GetNextToken(s1Tokenised, offset))
	{
		totalRatio += PartialRatio(token, s2Tokenised, buffers) * static_cast<float>(token.size());
		totalSize += token.size();
	}
	return totalSize == 0 ? 0.0f : totalRatio / static_cast<float>(totalSize);
}

float ImSearch::WeightedRatio(StrView s1,
	StrView s1Tokenised,
	StrView s2,
	StrView s2Tokenised,
	LevenshteinBuffers& buffers)
{
	const float ratio = Ratio(s1, s2, buffers);
	float score = ratio;

	const IndexT shorterSize = std::min(s1.size(), s2.size());
	const IndexT longerSize = std::max(s1.size(), s2.size());

	if (longerSize <= shorterSize + shorterSize / 2)
	{
		// skip calculating if it's not increasing the score anyways
		if (score < 0.95f)
		{
			score = std::max(score,
				Ratio(s1Tokenised, s2Tokenised, buffers) * 0.95f);
		}
	}
	else
	{
		const float weight = longerSize > shorterSize * 8 ? 0.5f : .8f;

		// skip calculating if it's not increasing the score anyways
		if (score < weight)
		{
			score = std::max(score,
				PartialRatio(s1, s2, buffers) * weight);
		}

		// skip calculating if it's not increasing the score anyways
		if (score < 0.95f * weight)
		{
			score = std::max(score,
				TokenPartialRatio(s1Tokenised, s2Tokenised, buffers) * 0.95f * weight);
		}
	}

	// Many strings can end up with the same score, e.g. when they all contain s1.
	// Break those ties in favour of the strings that are most similar to s1 overall.
	return std::min(score + ratio * 0.01f, 1.0f);
}

#endif // #ifndef IMGUI_DISABLE


