#pragma once
#include "imsearch.h"
#include "imgui.h"
#include "imgui_internal.h"

#ifndef IMGUI_DISABLE

#include <cstdint>
#include <cctype>

#include <string>
#include <vector>
#include <stack>
#include <algorithm>
#include <functional>
#include <unordered_map>
#include <limits>
#include <cstring>

namespace ImSearch
{
	using IndexT = std::uint32_t;

	//-----------------------------------------------------------------------------
	// [SECTION] Constants
	//-----------------------------------------------------------------------------

	// Anything below this score is not displayed to the user.
	constexpr float sDefaultCutoffStrength = .5f;

	constexpr IndexT sNullIndex = std::numeric_limits<IndexT>::max();

	//-----------------------------------------------------------------------------
	// [SECTION] Structs
	//-----------------------------------------------------------------------------

	struct StrView
	{
		StrView() = default;

		StrView(const std::string& string) :
			Str(string.data()),
			Len(static_cast<IndexT>(string.size()))
		{}

		StrView(const char* data) :
			Str(data),
			Len(static_cast<IndexT>(std::strlen(data)))
		{}

		StrView(const char* data, IndexT size) :
			Str(data),
			Len(size)
		{}

		const char* begin() const { return Str; }
		const char* end() const { return Str + Len; }
		const char* data() const { return Str; }
		IndexT size() const { return Len; }

		const char& operator[](IndexT i) const
		{
			IM_ASSERT(i < Len);
			return Str[i];
		}

		const char* Str{};
		IndexT Len{};
	};

	// Specialized storage for storing type-erased callbacks
	// Something like std::function would be simpler, but this over-uses memory if the small buffer turns out 
	// to be too big, or a massive performance tank if the SBO buffer is too small.
	// Instead, allocate all the callbacks contiguously into CallbackStorage.
	struct CallbackStorage
	{
		CallbackStorage() = default;
		CallbackStorage(const CallbackStorage&) = delete;
		CallbackStorage(CallbackStorage&& other) = delete;

		CallbackStorage& operator=(const CallbackStorage&) = delete;
		CallbackStorage& operator=(CallbackStorage&& other) = delete;

		~CallbackStorage();

		void Clear();

		Internal::CallbackBase& GetCallback(IndexT index);

		IndexT NumOfCallbacks() const;

		IndexT Emplace(Internal::CallbackBase&& callback);

		void GrowCapacity(size_t newCapacity);

		void* Data{};
		size_t Capacity{};
		size_t Size{};

		std::vector<size_t> Offsets{};
	};

	struct StringStorage
	{
		void Emplace(StrView data);

		StrView operator[](IndexT index) const;

		void Clear();

		void PopBack();

		bool operator==(const StringStorage& other) const;

		IndexT NumOfStrings() const
		{
			return static_cast<IndexT>(EndIndices.size());
		}

		std::vector<char> Buffer{};
		std::vector<size_t> EndIndices{};
	};

	struct Searchable
	{
		static constexpr IndexT sSynonymFlag = sNullIndex - 1;

		IndexT IndexOfFirstChild = sNullIndex;
		// IndexOfLastChild will be equal to sSynonymFlag if this is a synonym.
		// This saves some bytes, and is safe because synonyms dont have children
		IndexT IndexOfLastChild = sNullIndex;
		IndexT IndexOfParent = sNullIndex;
		IndexT IndexOfNextSibling = sNullIndex;
	};

	struct Input
	{
		ImSearch::StringStorage StringStorage{};

		std::vector<Searchable> Entries{};
		std::vector<float> Bonuses{};

		std::string UserQuery{};

		float CutoffStrength = sDefaultCutoffStrength;

		const void* ScorerVTable{};
		size_t ScorerConfigHash{};
	};

	struct ReusableBuffers
	{
		std::vector<float> Scores{};
		std::vector<IndexT> TempIndices{};
	};

	struct LevenshteinBuffers
	{
		std::vector<IndexT> Rows{};

		// For each character, a bitmask of where it occurs in the pattern.
		std::uint64_t CharMasks[256]{};
	};

	struct Output
	{
		std::vector<IndexT> DisplayOrder{};
		static constexpr IndexT sDisplayEndFlag = static_cast<IndexT>(1) << static_cast<IndexT>(std::numeric_limits<IndexT>::digits - 1);

		static IndexT GetIndex(IndexT displayOrderEntry) { return displayOrderEntry & ~sDisplayEndFlag; }
		static bool IsEnd(IndexT displayOrderEntry) { return (displayOrderEntry & sDisplayEndFlag) != 0; }

		std::string PreviewText{};
	};

	struct Result
	{
		ImSearch::Input Input{};
		ReusableBuffers Buffers{};
		ImSearch::Output Output{};
	};

	struct DisplayCallbacks
	{
		IndexT PushIndex = sNullIndex;
		IndexT PopIndex = sNullIndex;
	};

	struct LocalContext
	{
		ImSearchFlags Flags{};
		ImSearch::Input Input{};

		ImSearch::CallbackStorage CallbackStorage{};

		std::vector<ImSearch::DisplayCallbacks> DisplayCallbacks{};
		std::stack<IndexT> PushStack{};

		// Used for debugging. We don't need
		// to keep track of the actual stack
		// when the user is not actively searching,
		// so we only track the size to detect
		// push/pop underflows and overflows.
		int PushStackLevel{};

		ImSearch::Result Result{};
		bool HasSubmitted{};
		bool IsCollectingAllSubmissions{};

		// Used for clipping in combination with a tree-node like structure.
		// Assumption: because we open all nodes when search a tree-like structure, we can assume all entries
		// are open. We don't display nodes that are off-screen, so there's no way for the *user* to close nodes
		// without us knowing about it. We can therefore keep track of which entries were open or closed, and
		// clip based on that information. This breaks in two ways:
		// - Someone programmatically closes the tree nodes without us knowing/displaying that tree node.
		// - The order of submitted entries change, in which case we run one frame without the clipper to figure out 
		//   which nodes are closed.
		std::vector<bool> WasSeenAsClosed{};
	};

	struct HighlightZoneData
	{
		ImDrawList* DrawList{};
		int NumVerticesToSkip{};
		int NumChildWindowsToSkip{};
	};

	struct ScoringBeginData;
	struct ScoringData;

	class ImFuzzyScorer final : public ImSearchScorerBase
	{
	public:
		IMSEARCH_API void Begin(const ScoringBeginData& beginData) override;
		IMSEARCH_API float Score(const ScoringData& scoringData) override;

	private:
		IndexT GetMemoizedTokenisedStringIndex(StrView original);

		StringStorage StringBuffer{};
		std::unordered_map<ImU64, IndexT> StringHashToTokenizedStringIdx{};
		ImSearch::LevenshteinBuffers LevenshteinBuffers{};
		IndexT TokenizedUserQueryIdx{};
		StrView UserQuery{};
	};

	using DefaultScorer = ImFuzzyScorer;

	struct ImSearchContext
	{
		std::unordered_map<ImGuiID, LocalContext> Contexts{};
		std::stack<std::reference_wrapper<LocalContext>> ContextStack{};

		std::stack<float> CutoffStack{};

		ImSearch::DefaultScorer DefaultScorer{};
		std::stack<std::reference_wrapper<ImSearchScorerBase>> ScorersStack{};

		// Style and Colormaps
		ImSearchStyle Style{};
		ImVector<ImGuiColorMod> ColorModifiers{};

		StringStorage HighlightZoneStrings{};
		std::stack<HighlightZoneData> HighlightZoneStack{};
	};

	bool operator==(const StrView& lhs, const StrView& rhs);
	bool operator==(const Searchable& lhs, const Searchable& rhs);
	bool operator==(const Input& lhs, const Input& rhs);

	//-----------------------------------------------------------------------------
	// [SECTION] Context
	//-----------------------------------------------------------------------------

	// Some helper functions for generalising error-reporting.
	IMSEARCH_API LocalContext& GetLocalContext();
	IMSEARCH_API ImSearch::ImSearchContext& GetImSearchContext();

	IMSEARCH_API IndexT GetCurrentItem(LocalContext& context);

	// Is the context currently collecting submissions?
	// ImSearch does not store anything the program is submitting if the user
	// is not actively searching, for performance and memory reasons.
	IMSEARCH_API bool CanCollectSubmissions();

	IMSEARCH_API ImSearch::ImSearchScorerBase& GetScorer();

	//-----------------------------------------------------------------------------
	// [SECTION] Testing
	//-----------------------------------------------------------------------------

	IMSEARCH_API float GetScore(size_t index);

	IMSEARCH_API size_t GetDisplayOrderEntry(size_t index);

	//-----------------------------------------------------------------------------
	// [SECTION] Future API candidates
	//-----------------------------------------------------------------------------

	// Returns 0 if the user is not currently searching for anything
	IMSEARCH_API int GetNumMatchingItems();

	IMSEARCH_API float GetCutoffStrength();

	IMSEARCH_API void SetPreviewText(const char* preview);

	IMSEARCH_API const char* GetPreviewText();

	//-----------------------------------------------------------------------------
	// [SECTION] Fuzzy Searching & String Functions
	//-----------------------------------------------------------------------------

	IMSEARCH_API StrView GetLastToken(StrView s);

	IMSEARCH_API StrView GetNextToken(StrView s, IndexT& offset);

	IMSEARCH_API StrView GetStringNeededToCompletePartial(StrView partial, StrView complete);

	IMSEARCH_API IndexT MakeTokenisedString(StrView original, StringStorage& storage);

	IMSEARCH_API IndexT LevenshteinDistance(StrView s1, StrView s2, LevenshteinBuffers& buffers);

	IMSEARCH_API float Ratio(StrView s1, StrView s2, LevenshteinBuffers& buffers);

	IMSEARCH_API float PartialRatio(StrView s1, StrView s2, LevenshteinBuffers& buffers);

	IMSEARCH_API float TokenPartialRatio(StrView s1Tokenised, StrView s2Tokenised, LevenshteinBuffers& buffers);

	// The function used internally to score strings
	IMSEARCH_API float WeightedRatio(StrView s1,
		StrView s1Tokenised,
		StrView s2,
		StrView s2Tokenised,
		LevenshteinBuffers& buffers);
}

#endif // #ifndef IMGUI_DISABLE
