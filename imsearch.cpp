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

	static bool IsTokenChar(char c);

	static void DisplayToUser(ImSearch::LocalContext& context, const ImSearch::Result& result);

	static bool DoDrawnGlyphsMatch(
		const ImDrawList& drawList,
		int lhsIdxIdx,
		int rhsIdxIdx,
		int length);

	static void HighlightSubstrings(const char* substrStart,
		const char* substrEnd,
		ImDrawList* drawList,
		int startIdxIdx,
		int endIdxIdx);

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
	IM_ASSERT(ctx->cutoffStack.empty() && "There were more calls to PushCutoffStrength than to PopCutoffStrength");
	IM_ASSERT(ctx->scorersStack.empty() && "There were more calls to PushScorer than to PopScorer");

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
	LocalContext& localContext = context.contexts[imId];
	context.contextStack.emplace(localContext);

	localContext.hasSubmitted = false;
	localContext.flags = flags;

	return true;
}

void ImSearch::SearchBar(const char* hint)
{
	LocalContext& context = GetLocalContext();

	ImGui::SetNextItemWidth(-FLT_MIN);
	ImGui::SetNextItemShortcut(ImGuiMod_Ctrl | ImGuiKey_F);

	std::string& userQuery = context.input.userQuery;

	if (ImGui::IsWindowAppearing())
	{
		ImGui::SetKeyboardFocusHere();
		userQuery.clear();
	}

	ImGui::InputTextWithHint("##SearchBar",
		hint,
		const_cast<char*>(userQuery.c_str()),
		userQuery.capacity() + 1,
		ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_CallbackCompletion,
		+[](ImGuiInputTextCallbackData* data) -> int
		{
			LocalContext* capturedContext = static_cast<LocalContext*>(data->UserData);
			std::string& capturedQuery = capturedContext->input.userQuery;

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
				const std::string& newLastToken = capturedContext->result.output.previewText;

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

	if (availRect.Contains(iconRect))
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
			StrView previewToDisplay = GetStringNeededToCompletePartial(lastToken, context.result.output.previewText);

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
}

void ImSearch::Submit()
{
	LocalContext& context = GetLocalContext();
	Result& lastValidResult = context.result;

	context.input.cutoffStrength = GetCutoffStrength();

	ImSearchScorerBase& scorer = GetScorer();

	// Assumes the compiler put the vtable at the start of the struct
	// This should work even if RTTI is disabled
	const void* scorerBytes = &scorer;
	std::memcpy(&context.input.scorerVTable, scorerBytes, sizeof(void*));

	context.input.scorerConfigHash = scorer.GetConfigurationHash();

	if (!(lastValidResult.input == context.input))
	{
		lastValidResult.input = context.input;
		BringResultUpToDate(lastValidResult);
	}

	DisplayToUser(context, lastValidResult);

	context.hasSubmitted = true;
	context.input.stringStorage.Clear();
	context.input.entries.clear();
	context.input.bonuses.clear();
	context.displayCallbacks.clear();
	context.callbackStorage.Clear();
	IM_ASSERT(context.pushStackLevel == 0 && "There were more calls to PushSearchable than to PopSearchable");
}

void ImSearch::EndSearch()
{
	LocalContext& localContext = GetLocalContext();

	if (!localContext.hasSubmitted)
	{
		Submit();
	}

	ImGui::PopID();

	ImSearch::ImSearchContext& context = GetImSearchContext();
	context.contextStack.pop();
}

bool ImSearch::Internal::PushSearchable(PushCallback* callback, const char* name)
{
	LocalContext& context = GetLocalContext();

	IM_ASSERT(name != nullptr);
	IM_ASSERT(!context.hasSubmitted && "Tried calling PushSearchable after EndSearch or Submit");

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
			context.pushStackLevel++;
		}

		return pushResult;
	}

	const IndexT currentIndex = static_cast<IndexT>(context.input.entries.size());

	context.input.entries.emplace_back();
	context.input.stringStorage.Emplace(StrView{ name });

	// Note that callback can be null here, e.g. for synonyms
	context.displayCallbacks.emplace_back();

	if (callback != nullptr)
	{
		context.displayCallbacks.back().pushIndex = context.callbackStorage.Emplace(std::move(*callback));
	}

	if (!context.pushStack.empty())
	{
		Searchable& searchable = context.input.entries.back();

		const IndexT parentIndex = context.pushStack.top();
		searchable.indexOfParent = parentIndex;

		Searchable& parent = context.input.entries[parentIndex];

		if (parent.indexOfFirstChild == sNullIndex)
		{
			parent.indexOfFirstChild = currentIndex;
			parent.indexOfLastChild = currentIndex;
		}
		else
		{
			const IndexT prevIndex = parent.indexOfLastChild;
			parent.indexOfLastChild = currentIndex;
			IM_ASSERT(prevIndex != sNullIndex);

			Searchable& prevSibling = context.input.entries[prevIndex];
			prevSibling.indexOfNextSibling = currentIndex;
		}
	}

	context.pushStack.emplace(currentIndex);
	context.pushStackLevel++;
	return true;
}

void ImSearch::PopSearchable()
{
	Internal::PopSearchable(nullptr);
}

void ImSearch::PushCutoffStrength(float value)
{
	ImSearchContext& context = GetImSearchContext();
	context.cutoffStack.emplace(value);
}

void ImSearch::PopCutoffStrength()
{
	ImSearchContext& context = GetImSearchContext();

	IM_ASSERT(!context.cutoffStack.empty() && "Called PopCutoffStrength too many times!");
	context.cutoffStack.pop();
}

void ImSearch::Internal::PopSearchable(PopCallback* callback)
{
	LocalContext& context = GetLocalContext();

	context.pushStackLevel--;
	IM_ASSERT(context.pushStackLevel >= 0 && "Called PopSearchable too many times!");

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
		context.displayCallbacks[indexOfCurrentCategory].popIndex = context.callbackStorage.Emplace(std::move(*callback));
	}

	context.pushStack.pop();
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
	if (context.input.bonuses.size() <= indexOfCurrentCategory)
	{
		context.input.bonuses.resize(indexOfCurrentCategory + 1);
	}
	context.input.bonuses[indexOfCurrentCategory] = bonus;
}

void ImSearch::AddSynonym(const char* synonym)
{
	// Ensure there is an active 'parent' item
	// to add the synonym to; no point in adding
	// synonyms at the root level, and if you did,
	// you did something wrong.
	LocalContext& context = GetLocalContext();

	IM_UNUSED(context);
	IM_ASSERT(context.pushStackLevel > 0 && "AddSynonym must be called between PushSearchable and PopSearchable. See imsearch_demo.cpp");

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
	context.input.userQuery = std::string{ query };
}

const char* ImSearch::GetUserQuery()
{
	LocalContext& context = GetLocalContext();
	return context.input.userQuery.c_str();
}

ImSearchStyle& ImSearch::GetStyle()
{
	ImSearchContext& context = GetImSearchContext();
	return context.style;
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
	backup.BackupValue = context.style.Colors[idx];
	context.colorModifiers.push_back(backup);
	context.style.Colors[idx] = col;
}

void ImSearch::PopStyleColor(int count)
{
	ImSearchContext& context = GetImSearchContext();
	IM_ASSERT_USER_ERROR(count <= context.colorModifiers.size(), "You can't pop more modifiers than have been pushed!");
	while (count > 0)
	{
		ImGuiColorMod& backup = context.colorModifiers.back();
		context.style.Colors[backup.Col] = backup.BackupValue;
		context.colorModifiers.pop_back();
		count--;
	}
}

void ImSearch::PushScorer(ImSearchScorerBase& scorer)
{
	ImSearchContext& context = GetImSearchContext();
	context.scorersStack.push(std::ref(scorer));
}

void ImSearch::PopScorer(int count)
{
	ImSearchContext& context = GetImSearchContext();
	IM_ASSERT_USER_ERROR(count <= static_cast<int>(context.scorersStack.size()), "You can't pop more scorers than have been pushed!");
	while (count > 0)
	{
		context.scorersStack.pop();
		count--;
	}
}

//-----------------------------------------------------------------------------
// [SECTION] Definitions from static functions
//-----------------------------------------------------------------------------

void ImSearch::BringResultUpToDate(Result& result)
{
	AssignInitialScores(result.input, result.buffers);
	PropagateScoreToChildren(result.input, result.buffers);
	PropagateScoreToParents(result.input, result.buffers);
	GenerateDisplayOrder(result.input, result.buffers, result.output);
	FindStringToAppendOnAutoComplete(result.input, result.output);
}

void ImSearch::AssignInitialScores(const Input& input, ReusableBuffers& buffers)
{
	buffers.scores.resize(input.entries.size());

	ImSearchContext& context = GetImSearchContext();

	ImSearchScorerBase& scorer = context.scorersStack.empty() ? context.defaultScorer : context.scorersStack.top().get();

	{
		ScoringBeginData beginData{};
		beginData.userQuery = input.userQuery.c_str();
		beginData.userQueryLen = input.userQuery.size();

		scorer.Begin(beginData);
	}

	for (IndexT i = 0; i < static_cast<IndexT>(input.entries.size()); i++)
	{
		const StrView text = input.stringStorage[i];

		ScoringData scoreData{};
		scoreData.text = text.data();
		scoreData.textLen = text.size();

		float score = scorer.Score(scoreData);

		if (i < static_cast<IndexT>(input.bonuses.size()))
		{
			score += input.bonuses[i];
		}

		buffers.scores[i] = score;
	}

	scorer.End();
}

void ImSearch::PropagateScoreToChildren(const Input& input, ReusableBuffers& buffers)
{
	// Each node can only be the child of ONE parent.
	// Children can only be submitted AFTER their parent.
	// When iterating over the nodes, we will always
	// encounter a parent before a child.
	for (IndexT parentIndex = 0; parentIndex < static_cast<IndexT>(input.entries.size()); parentIndex++)
	{
		const Searchable& parent = input.entries[parentIndex];
		const float parentScore = buffers.scores[parentIndex];

		for (IndexT childIndex = parent.indexOfFirstChild;
			childIndex != sNullIndex;
			childIndex = input.entries[childIndex].indexOfNextSibling)
		{
			float& childScore = buffers.scores[childIndex];
			childScore = std::max(childScore, parentScore);
		}
	}
}

void ImSearch::PropagateScoreToParents(const Input& input, ReusableBuffers& buffers)
{
	// Children can only be submitted AFTER their parent.
	// When iterating over the entries in reverse, we will
	// always reach a node's child before the node itself.
	for (IndexT childIndex = static_cast<IndexT>(input.entries.size()); childIndex-- > 0;)
	{
		const IndexT parentIndex = input.entries[childIndex].indexOfParent;

		if (parentIndex == sNullIndex)
		{
			continue;
		}

		const float childScore = buffers.scores[childIndex];
		float& parentScore = buffers.scores[parentIndex];
		parentScore = std::max(parentScore, childScore);
	}
}

void ImSearch::GenerateDisplayOrder(const Input& input, ReusableBuffers& buffers, Output& output)
{
	output.displayOrder.clear();
	buffers.tempIndices.clear();

	const float cutoffStrength = input.cutoffStrength;

	for (IndexT i = 0; i < static_cast<IndexT>(input.entries.size()); i++)
	{
		if (input.entries[i].indexOfParent == sNullIndex
			&& buffers.scores[i] >= cutoffStrength)
		{
			buffers.tempIndices.emplace_back(i);
		}
	}

	AppendToDisplayOrder(input,
		buffers,
		cutoffStrength,
		0,
		static_cast<IndexT>(buffers.tempIndices.size()),
		output);
}

void ImSearch::AppendToDisplayOrder(const Input& input,
	ReusableBuffers& buffers,
	float cutoffStrength,
	IndexT startInIndicesBuffer,
	IndexT endInIndicesBuffer,
	Output& output)
{
	std::stable_sort(buffers.tempIndices.begin() + startInIndicesBuffer,
		buffers.tempIndices.begin() + endInIndicesBuffer,
		[&](IndexT lhsIndex, IndexT rhsIndex) -> bool
		{
			const float lhsScore = buffers.scores[lhsIndex];
			const float rhsScore = buffers.scores[rhsIndex];

			return lhsScore > rhsScore;
		});

	for (IndexT indexInIndicesBuffer = startInIndicesBuffer; indexInIndicesBuffer < endInIndicesBuffer; indexInIndicesBuffer++)
	{
		IndexT searchableIndex = buffers.tempIndices[indexInIndicesBuffer];

		const IndexT nextStartInIndicesBuffer = static_cast<IndexT>(buffers.tempIndices.size());

		output.displayOrder.emplace_back(searchableIndex);

		const Searchable& searchable = input.entries[searchableIndex];
		for (IndexT childIndex = searchable.indexOfFirstChild;
			childIndex != sNullIndex;
			childIndex = input.entries[childIndex].indexOfNextSibling)
		{
			if (buffers.scores[childIndex] >= cutoffStrength)
			{
				buffers.tempIndices.emplace_back(childIndex);
			}
		}

		const IndexT nextEndInIndicesBuffer = static_cast<IndexT>(buffers.tempIndices.size());

		AppendToDisplayOrder(input,
			buffers,
			cutoffStrength,
			nextStartInIndicesBuffer,
			nextEndInIndicesBuffer,
			output);

		output.displayOrder.emplace_back(searchableIndex | Output::sDisplayEndFlag);
	}
}

void ImSearch::FindStringToAppendOnAutoComplete(const Input& input, Output& output)
{
	output.previewText.clear();

	const StrView tokenToComplete = GetLastToken(input.userQuery);

	if (tokenToComplete.size() == 0)
	{
		return;
	}

	for (const IndexT indexAndFlag : output.displayOrder)
	{
		if (Output::IsEnd(indexAndFlag))
		{
			continue;
		}

		const IndexT index = Output::GetIndex(indexAndFlag);
		const StrView text = input.stringStorage[index];
		IndexT offset = 0;
		for (StrView token = GetNextToken(text, offset); token.size() != 0; token = GetNextToken(text, offset))
		{
			if (GetStringNeededToCompletePartial(tokenToComplete, token).len != 0)
			{
				output.previewText = { token.data(), token.size() };
				return;
			}
		}
	}
}

void ImSearch::DisplayToUser(LocalContext& context, const Result& result)
{
	const std::string& userQuery = result.input.userQuery;
	const bool isUserSearching = !userQuery.empty();
	ImGui::PushID(isUserSearching);

	const std::vector<IndexT>& displayOrder = result.output.displayOrder;

	const bool hasHighlighting = isUserSearching && (context.flags & ImSearchFlags_NoTextHighlighting) == 0;
	if (hasHighlighting)
	{
		BeginHighlightZone(userQuery.c_str());
	}

	for (auto it = displayOrder.begin(); it != displayOrder.end(); ++it)
	{
		const IndexT index = Output::GetIndex(*it);

		const DisplayCallbacks& callbacks = context.displayCallbacks[index];

		if (Output::IsEnd(*it))
		{
			if (callbacks.popIndex != sNullIndex)
			{
				Internal::PopCallback& popper = static_cast<Internal::PopCallback&>(context.callbackStorage.GetCallback(callbacks.popIndex));
				popper.Pop();
			}
			continue;
		}

		if (callbacks.pushIndex == sNullIndex)
		{
			continue;
		}

		if (isUserSearching)
		{
			ImGui::SetNextItemOpen(true, ImGuiCond_Once);
		}

		Internal::PushCallback& pusher = static_cast<Internal::PushCallback&>(context.callbackStorage.GetCallback(callbacks.pushIndex));
		const StrView text = result.input.stringStorage[index];

		if (pusher.Push(text.data()))
		{
			continue;
		}

		// The user start function was called, but returned false.
		// We need to avoid displaying this searchable's children,
		// and make sure we call the corresponding pop callback
		it = std::find(it + 1, displayOrder.end(), index | Output::sDisplayEndFlag);
		IM_ASSERT(it != displayOrder.end());
	}

	if (hasHighlighting)
	{
		EndHighlightZone();
	}

	ImGui::PopID();
}

bool ImSearch::DoDrawnGlyphsMatch(const ImDrawList& drawList,
	int lhsIdxIdx,
	int rhsIdxIdx,
	int length)
{
	for (int i = 0; i < length; i++)
	{
		const ImVec2 expectedCurr = drawList.VtxBuffer[drawList.IdxBuffer[lhsIdxIdx + i]].uv;
		const ImVec2 actualCurr = drawList.VtxBuffer[drawList.IdxBuffer[rhsIdxIdx + i]].uv;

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

	if (data != nullptr)
	{
		ImGui::MemFree(data);
	}
}

void ImSearch::CallbackStorage::Clear()
{
	for (IndexT i = 0; i < NumOfCallbacks(); i++)
	{
		Internal::CallbackBase& callback = GetCallback(i);
		callback.~CallbackBase();
	}

	offsets.clear();
	size = 0;
}

ImSearch::Internal::CallbackBase& ImSearch::CallbackStorage::GetCallback(IndexT index)
{
	size_t offset = offsets[index];
	Internal::CallbackBase& callback = *reinterpret_cast<Internal::CallbackBase*>(static_cast<char*>(data) + offset);
	return callback;
}

ImSearch::IndexT ImSearch::CallbackStorage::NumOfCallbacks() const
{
	return static_cast<IndexT>(offsets.size());
}

ImSearch::IndexT ImSearch::CallbackStorage::Emplace(Internal::CallbackBase&& callback)
{
	int functorSize{};
	int functorAlignment{};
	callback.GetSizeAndAlignment(functorSize, functorAlignment);

	void* functorDest = static_cast<char*>(data) + size;
	size_t space = capacity - size;

	if (data == nullptr
		|| std::align(functorAlignment, functorSize, functorDest, space) == nullptr)
	{
		size_t newCapacity = capacity == 0 ? functorSize * 16 : capacity * 2;
		GrowCapacity(newCapacity);
		return Emplace(std::move(callback));
	}

	IndexT ret = NumOfCallbacks();
	offsets.push_back(static_cast<char*>(functorDest) - static_cast<char*>(data));
	size = capacity - space + functorSize;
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
		size_t offset = offsets[i];
		void* callbackAddress = static_cast<char*>(newData) + offset;
		callbackToMove.MoveTo(callbackAddress);
		callbackToMove.~CallbackBase();
	}

	if (data != nullptr)
	{
		ImGui::MemFree(data);
	}

	data = newData;

	capacity = newCapacity;
}

void ImSearch::StringStorage::Emplace(StrView data)
{
	const size_t dataSize = data.size() + 1;

	if (endIndices.empty())
	{
		endIndices.push_back(dataSize);
	}
	else
	{
		endIndices.push_back(endIndices.back() + dataSize);
	}

	const size_t oldBufferSize = buffer.size();
	const size_t newBufferSize = oldBufferSize + dataSize;

	buffer.resize(newBufferSize);
	std::memcpy(buffer.data() + oldBufferSize, data.data(), dataSize - 1);
}

ImSearch::StrView ImSearch::StringStorage::operator[](const IndexT index) const
{
	const size_t startIndex = index == 0 ? 0 : endIndices[index - 1];
	const size_t endIndex = endIndices[index];
	return { &buffer[startIndex], static_cast<IndexT>(endIndex - startIndex - 1) };
}

void ImSearch::StringStorage::Clear()
{
	buffer.clear();
	endIndices.clear();
}

bool ImSearch::StringStorage::operator==(const StringStorage& other) const
{
	// Early out if the size of either buffer does not match
	return endIndices.size() == other.endIndices.size()
		&& buffer.size() == other.buffer.size()
		&& endIndices == other.endIndices
		&& buffer == other.buffer;
}

bool ImSearch::operator==(const StrView& lhs, const StrView& rhs)
{
	return lhs.len == rhs.len
		&& ((lhs.str == nullptr && rhs.str == nullptr)
			|| memcmp(lhs.str, rhs.str, lhs.len) == 0);
}

bool ImSearch::operator==(const Searchable& lhs, const Searchable& rhs)
{
	return lhs.indexOfFirstChild == rhs.indexOfFirstChild
		&& lhs.indexOfLastChild == rhs.indexOfLastChild
		&& lhs.indexOfParent == rhs.indexOfParent
		&& lhs.indexOfNextSibling == rhs.indexOfNextSibling;
}

bool ImSearch::operator==(const Input& lhs, const Input& rhs)
{
	return lhs.userQuery == rhs.userQuery
		&& lhs.entries == rhs.entries
		&& lhs.bonuses == rhs.bonuses
		&& lhs.scorerVTable == rhs.scorerVTable
		&& lhs.scorerConfigHash == rhs.scorerConfigHash
		&& lhs.stringStorage == rhs.stringStorage
		&& std::equal_to<float>{}(lhs.cutoffStrength, rhs.cutoffStrength); // Avoids -Wfloat-equal warning
}

ImSearch::LocalContext& ImSearch::GetLocalContext()
{
	ImSearch::ImSearchContext& context = GetImSearchContext();
	IM_ASSERT(!context.contextStack.empty() && "Not currently in between a ImSearch::BeginSearch and ImSearch::EndSearch");
	return context.contextStack.top();
}

ImSearch::ImSearchContext& ImSearch::GetImSearchContext()
{
	ImSearch::ImSearchContext* context = ImSearch::GetCurrentContext();
	IM_ASSERT(sContext != nullptr && "An ImSearchContext has not been created, see ImSearch::CreateContext");
	return *context;
}

ImSearch::IndexT ImSearch::GetCurrentItem(ImSearch::LocalContext& context)
{
	IM_ASSERT(!context.pushStack.empty() && "No active object; can only be called after PushSearchable");
	IM_ASSERT(!context.hasSubmitted && "No active object; Submit (or EndSearch) has already been called");
	return context.pushStack.top();
}

bool ImSearch::CanCollectSubmissions()
{
	return *ImSearch::GetUserQuery() != '\0';
}

ImSearch::ImSearchScorerBase& ImSearch::GetScorer()
{
	ImSearchContext& context = GetImSearchContext();
	return context.scorersStack.empty() ? context.defaultScorer : context.scorersStack.top().get();
}

float ImSearch::GetScore(size_t index)
{
	LocalContext& context = GetLocalContext();
	auto& scores = context.result.buffers.scores;

	if (index >= scores.size())
	{
		return -1.0f;
	}

	return scores[index];
}

size_t ImSearch::GetDisplayOrderEntry(size_t index)
{
	LocalContext& context = GetLocalContext();
	auto& displayOrder = context.result.output.displayOrder;

	if (index >= displayOrder.size())
	{
		return std::numeric_limits<size_t>::max();
	}
	return displayOrder[index];
}

int ImSearch::GetNumItemsFilteredOut()
{
	const LocalContext& context = GetLocalContext();
	const auto& displayOrder = context.result.output.displayOrder;

	int numInDisplayOrder{};

	for (IndexT flagAndIndex : displayOrder)
	{
		numInDisplayOrder += !Output::IsEnd(flagAndIndex);
	}
	const int numSubmitted = static_cast<int>(context.result.input.entries.size());
	IM_ASSERT(numInDisplayOrder <= numSubmitted);

	return numSubmitted - numInDisplayOrder;
}

float ImSearch::GetCutoffStrength()
{
	ImSearchContext& context = GetImSearchContext();
	return context.cutoffStack.empty() ? sDefaultCutoffStrength : context.cutoffStack.top();
}

void ImSearch::SetPreviewText(const char* preview)
{
	GetLocalContext().result.output.previewText = std::string{ preview };
}

const char* ImSearch::GetPreviewText()
{
	return GetLocalContext().result.output.previewText.c_str();
}

void ImSearch::BeginHighlightZone(const char* textToHighlight)
{
	ImGuiStorage* storage = ImGui::GetStateStorage();

	storage->SetVoidPtr(ImGui::GetID("TextToHighlight"), ImStrdup(textToHighlight));

	ImDrawList* drawList = ImGui::GetWindowDrawList();
	storage->SetInt(ImGui::GetID("StartIdxIdx"), drawList->IdxBuffer.size());
}

void ImSearch::EndHighlightZone()
{
	ImGuiStorage* storage = ImGui::GetStateStorage();
	ImDrawList* drawList = ImGui::GetWindowDrawList();

	char* str = static_cast<char*>(storage->GetVoidPtr(ImGui::GetID("TextToHighlight")));
	const int prevIdxEnd = storage->GetInt(ImGui::GetID("StartIdxIdx"));

	HighlightSubstrings(str,
		str + strlen(str),
		drawList,
		prevIdxEnd,
		drawList->IdxBuffer.size());

	IM_FREE(str);
}

void ImSearch::HighlightSubstrings(const char* substrStart,
	const char* substrEnd,
	ImDrawList* drawList,
	int startIdxIdx,
	int endIdxIdx)
{
	const ImU32 textCol = ImSearch::GetColorU32(ImSearchCol_TextHighlighted);
	const ImU32 textBgCol = ImSearch::GetColorU32(ImSearchCol_TextHighlightedBg);

	struct DrawnGlyph
	{
		DrawnGlyph(ImDrawList& l, char character)
		{
			idxIdxStart = l.IdxBuffer.size();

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

			idxIdxEnd = l.IdxBuffer.size();
		}
		int idxIdxStart{};
		int idxIdxEnd{};
	};
	ImVector<DrawnGlyph> glyphs{};

	for (const char* ch = substrStart; ch < substrEnd; ch++)
	{
		const char lower = static_cast<char>(std::tolower(static_cast<unsigned char>(*ch)));
		const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(*ch)));

		glyphs.push_back(DrawnGlyph{ *drawList, lower });

		// Reuse the lowercase glyph for caseless characters, e.g. digits
		glyphs.push_back(lower == upper ? glyphs.back() : DrawnGlyph{ *drawList, upper });
	}

	for (int matchStart = startIdxIdx; matchStart < endIdxIdx; matchStart++)
	{
		int matchEnd = matchStart;

		for (int chIdx = 0; chIdx < substrEnd - substrStart; chIdx++)
		{
			bool anyGlyphMatching = false;

			for (int i = 0; i < 2; i++)
			{
				const DrawnGlyph& glyph = glyphs[(chIdx * 2) + i];
				const int glyphLength = glyph.idxIdxEnd - glyph.idxIdxStart;

				const int nextMatchEnd = matchEnd + glyphLength;

				if (nextMatchEnd <= endIdxIdx
					&& DoDrawnGlyphsMatch(
						*drawList,
						glyph.idxIdxStart,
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

		for (int idxIdx = matchStart; idxIdx < matchEnd; idxIdx++)
		{
			ImDrawVert& vert = drawList->VtxBuffer[drawList->IdxBuffer[idxIdx]];
			vert.col = textCol;
			bounds.Add(vert.pos);
		}

		const ImVec2 padding = ImGui::GetStyle().FramePadding;
		bounds.Expand(ImVec2{ padding.x * .5f, padding.y * .5f });

		drawList->AddRectFilled(bounds.Min, bounds.Max, textBgCol);

		const int count = matchEnd - matchStart;
		drawList->PrimReserve(count, 0);

		for (int idxIdx = matchStart; idxIdx < matchEnd; idxIdx++)
		{
			drawList->PrimWriteIdx(drawList->IdxBuffer[idxIdx]);
		}
	}
}

void ImSearch::ImFuzzyScorer::Begin(const ScoringBeginData& beginData)
{
	userQuery = { beginData.userQuery, static_cast<IndexT>(beginData.userQueryLen) };
	tokenizedUserQueryIdx = GetMemoizedTokenisedStringIndex(userQuery);
}

float ImSearch::ImFuzzyScorer::Score(const ScoringData& scoringData)
{
	StrView text = { scoringData.text, static_cast<IndexT>(scoringData.textLen) };
	StrView tokenizedText = stringBuffer[GetMemoizedTokenisedStringIndex(text)];

	StrView tokenizedUserQuery = stringBuffer[tokenizedUserQueryIdx];

	return WeightedRatio(userQuery,
		tokenizedUserQuery,
		text,
		tokenizedText,
		levenshteinBuffers);
}

ImSearch::IndexT ImSearch::ImFuzzyScorer::GetMemoizedTokenisedStringIndex(StrView original)
{
	ImU64 hash = 14695981039346656037ULL;
	for (char c : original)
	{
		hash ^= static_cast<unsigned char>(c);
		hash *= 1099511628211ULL;
	}

	auto it = stringHashToTokenizedStringIdx.find(hash);

	if (it == stringHashToTokenizedStringIdx.end())
	{
		IndexT idx = MakeTokenisedString(original, stringBuffer);
		// Note we only check the hash, we don't store the original string.
		// This leads to incorrect behaviour if there is a hash collision, but
		// is incredibly rare to happen in practice: 
		// (1 in 3.7 billion chance at 100k entries, 1 in 37 million at 1M entries)
		// This could lead to scoring being slightly wrong 
		it = stringHashToTokenizedStringIdx.emplace(hash, idx).first;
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
		storage.endIndices.push_back(tokenIndex);
	}

	const auto sortedTokensBegin = storage.endIndices.begin() + endTokenIndex;
	const auto sortedTokensEnd = storage.endIndices.end();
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
	const size_t resultEnd = static_cast<size_t>(result - storage.buffer.data()) + 1;
	storage.endIndices[resultIndex] = resultEnd;
	storage.endIndices.resize(resultIndex + 1);
	storage.buffer.resize(resultEnd);

	return resultIndex;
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
	while (s1.len > 0
		&& s2.len > 0
		&& *s1.str == *s2.str)
	{
		s1.len--;
		s2.len--;
		s1.str++;
		s2.str++;
	}

	/* strip common suffix */
	while (s1.len > 0 && s2.len > 0 && s1.str[s1.len - 1] == s2.str[s2.len - 1])
	{
		s1.len--;
		s2.len--;
	}

	/* catch trivial cases */
	if (s1.len == 0)
	{
		return s2.len;
	}
	if (s2.len == 0)
	{
		return s1.len;
	}

	/* make the inner cycle (i.e. s2.str) the longer one */
	if (s1.len > s2.len)
	{
		ImSwap(s1, s2);
	}
	/* check s1.len == 1 separately */
	if (s1.len == 1)
	{
		return s2.len + 1 - 2 * (memchr(s2.str, *s1.str, s2.len) != nullptr);
	}

	// This distance only counts insertions and deletions, so it equals
	// s1.len + s2.len - 2 * (length of the longest common subsequence).
	// If s1 fits in 64 bits, the bit-parallel algorithm by Allison and Dix (1986),
	// as formulated by Hyyro (2004), finds that length with a handful of operations
	// per character of s2, instead of one step per pair of characters.
	if (s1.len <= 64)
	{
		std::uint64_t* charMasks = buffers.charMasks;
		for (i = 0; i < s1.len; i++)
		{
			charMasks[static_cast<unsigned char>(s1.str[i])] |= static_cast<std::uint64_t>(1) << i;
		}

		// The zero bits in the lowest s1.len bits mark where the longest
		// common subsequence so far gains a character
		std::uint64_t notInSubsequence = ~static_cast<std::uint64_t>(0);
		for (i = 0; i < s2.len; i++)
		{
			const std::uint64_t matches = notInSubsequence & charMasks[static_cast<unsigned char>(s2.str[i])];
			notInSubsequence = (notInSubsequence + matches) | (notInSubsequence - matches);
		}

		// Leave charMasks zeroed for the next call
		for (i = 0; i < s1.len; i++)
		{
			charMasks[static_cast<unsigned char>(s1.str[i])] = 0;
		}

		std::uint64_t inSubsequence = ~notInSubsequence;
		if (s1.len < 64)
		{
			inSubsequence &= (static_cast<std::uint64_t>(1) << s1.len) - 1;
		}

		IndexT subsequenceLen = 0;
		while (inSubsequence != 0)
		{
			inSubsequence &= inSubsequence - 1;
			subsequenceLen++;
		}

		return s1.len + s2.len - 2 * subsequenceLen;
	}

	s1.len++;
	s2.len++;

	/* initialize first row */
	buffers.rows.resize(s2.len);
	row = buffers.rows.data();
	end = row + s2.len - 1;
	for (i = 0; i < s2.len; i++)
	{
		row[i] = i;
	}

	/* go through the matrix and compute the costs.  yes, this is an extremely
	 * obfuscated version, but also extremely memory-conservative and relatively
	 * fast.  */
	for (i = 1; i < s1.len; i++)
	{
		IndexT* p = row + 1;
		const char char1 = s1.str[i - 1];
		const char* char2p = s2.str;
		IndexT D = i;
		IndexT x = i;
		while (p <= end)
		{
			if (char1 == *(char2p++))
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

	float maxRatio = 0.0f;
	for (IndexT i = 0; i <= longer.size() - shorter.size(); i++)
	{
		const float ratio = Ratio(shorter,
			{ &longer[i], shorter.size() }, // Window into longer
			buffers);
		maxRatio = std::max(maxRatio, ratio);

		if (maxRatio >= 1.0f)
		{
			break;
		}
	}
	return maxRatio;
}

float ImSearch::WeightedRatio(StrView s1,
	StrView s1Tokenised,
	StrView s2,
	StrView s2Tokenised,
	LevenshteinBuffers& buffers)
{
	float score = Ratio(s1, s2, buffers);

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
				PartialRatio(s1Tokenised, s2Tokenised, buffers) * 0.95f * weight);
		}
	}

	return score;
}

#endif // #ifndef IMGUI_DISABLE


