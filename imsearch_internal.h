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
			str(string.data()),
			len(static_cast<IndexT>(string.size()))
		{}

		StrView(const char* data) :
			str(data),
			len(static_cast<IndexT>(std::strlen(data)))
		{}

		StrView(const char* data, IndexT size) :
			str(data),
			len(size)
		{}

		const char* begin() const { return str; }
		const char* end() const { return str + len; }
		const char* data() const { return str; }
		IndexT size() const { return len; }

		const char& operator[](IndexT i) const
		{
			IM_ASSERT(i < len);
			return str[i];
		}

		const char* str{};
		IndexT len{};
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

		void* data{};
		size_t capacity{};
		size_t size{};

		std::vector<size_t> offsets{};
	};

	struct StringStorage
	{
		void Emplace(StrView data);

		StrView operator[](IndexT index) const;

		void Clear();

		bool operator==(const StringStorage& other) const;

		IndexT NumOfStrings() const
		{
			return static_cast<IndexT>(endIndices.size());
		}

		std::vector<char> buffer{};
		std::vector<size_t> endIndices{};
	};

	struct Searchable
	{
		IndexT indexOfFirstChild = sNullIndex;
		IndexT indexOfLastChild = sNullIndex;
		IndexT indexOfParent = sNullIndex;
		IndexT indexOfNextSibling = sNullIndex;
	};

	struct Input
	{
		StringStorage stringStorage{};

		std::vector<Searchable> entries{};
		std::vector<float> bonuses{};

		std::string userQuery{};

		float cutoffStrength = sDefaultCutoffStrength;

		const void* scorerVTable{};
		size_t scorerConfigHash{};
	};

	struct ReusableBuffers
	{
		std::vector<float> scores{};
		std::vector<IndexT> tempIndices{};
	};

	struct LevenshteinBuffers
	{
		std::vector<IndexT> rows{};

		// For each character, a bitmask of where it occurs in the pattern.
		std::uint64_t charMasks[256]{};
	};

	struct Output
	{
		std::vector<IndexT> displayOrder{};
		static constexpr IndexT sDisplayEndFlag = static_cast<IndexT>(1) << static_cast<IndexT>(std::numeric_limits<IndexT>::digits - 1);

		static IndexT GetIndex(IndexT displayOrderEntry) { return displayOrderEntry & ~sDisplayEndFlag; }
		static bool IsEnd(IndexT displayOrderEntry) { return (displayOrderEntry & sDisplayEndFlag) != 0; }

		std::string previewText{};
	};

	struct Result
	{
		Input input{};
		ReusableBuffers buffers{};
		Output output{};
	};

	struct DisplayCallbacks
	{
		IndexT pushIndex = sNullIndex;
		IndexT popIndex = sNullIndex;
	};

	struct LocalContext
	{
		ImSearchFlags flags{};
		Input input{};

		CallbackStorage callbackStorage{};

		std::vector<DisplayCallbacks> displayCallbacks{};
		std::stack<IndexT> pushStack{};

		// Used for debugging. We don't need
		// to keep track of the actual stack
		// when the user is not actively searching,
		// so we only track the size to detect
		// push/pop underflows and overflows.
		int pushStackLevel{};

		Result result{};
		bool hasSubmitted{};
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

		StringStorage stringBuffer{};
		std::unordered_map<ImU64, IndexT> stringHashToTokenizedStringIdx{};
		LevenshteinBuffers levenshteinBuffers{};
		IndexT tokenizedUserQueryIdx{};
		StrView userQuery{};
	};

	using DefaultScorer = ImFuzzyScorer;

	struct ImSearchContext
	{
		std::unordered_map<ImGuiID, LocalContext> contexts{};
		std::stack<std::reference_wrapper<LocalContext>> contextStack{};

		std::stack<float> cutoffStack{};

		DefaultScorer defaultScorer{};
		std::stack<std::reference_wrapper<ImSearchScorerBase>> scorersStack{};

		// Style and Colormaps
		ImSearchStyle style{};
		ImVector<ImGuiColorMod> colorModifiers{};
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
	// ImSearch does not store anything the programm is submitting if the user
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

	IMSEARCH_API int GetNumItemsFilteredOut();

	IMSEARCH_API float GetCutoffStrength();

	IMSEARCH_API void SetPreviewText(const char* preview);

	IMSEARCH_API const char* GetPreviewText();

	IMSEARCH_API void BeginHighlightZone(const char* textToHighlight);

	IMSEARCH_API void EndHighlightZone();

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

	// The function used internally to score strings
	IMSEARCH_API float WeightedRatio(StrView s1,
		StrView s1Tokenised,
		StrView s2,
		StrView s2Tokenised,
		LevenshteinBuffers& buffers);
}

#endif // #ifndef IMGUI_DISABLE
