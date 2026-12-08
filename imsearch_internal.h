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
		StrView(const std::string& str) :
			mData(str.data()),
			mSize(static_cast<IndexT>(str.size())) {}
		StrView(const char* data, IndexT size) :
			mData(data),
			mSize(size) {}

		const char* begin() const { return mData; }
		const char* end() const { return mData + mSize; }
		const char* data() const { return mData; }
		IndexT size() const { return mSize; }

		const char& operator[](IndexT i) const { IM_ASSERT(i < mSize); return mData[i]; }

		const char* mData{};
		IndexT mSize{};
	};

	// Here is why we are using VTables instead of just std::function:
	// std::function's SBO optimisation means it might consume
	// more memory than needed if the user has not captured anything,
	// and if the user is capturing more than fits in the SBO storage,
	// performance tanks due to the many heap allocations. Now,
	// the Callback is slower than using std::function, it makes
	// the implementation and API slightly more complicated, BUT, if we
	// were to release with std::function in the public API, I would not
	// be able to get rid of std::function without breaking forward
	// compatibility in the future. By keeping the concept of how functors
	// are stored abstracted away in the backend, it can be optimised in
	// the future without breaking API.
	struct Callback
	{
		Callback() = default;

		Callback(void* originalFunctor, ImSearch::Internal::VTable vTable);

		Callback(const Callback&) = delete;
		Callback(Callback&& other) noexcept;

		Callback& operator=(const Callback&) = delete;
		Callback& operator=(Callback&& other) noexcept;

		~Callback();

		operator bool() const { return mUserFunctor != nullptr; }

		// PushSearchable
		bool operator()(const char* name) const;

		// PopSearchable
		void operator()() const;

		static bool InvokeAsPushSearchable(ImSearch::Internal::VTable vTable, void* userFunctor, const char* name);
		static void InvokeAsPopSearchable(ImSearch::Internal::VTable vTable, void* userFunctor);

		void ClearData();

		enum VTableModes
		{
			Invoke = 0,
			MoveConstruct = 1,
			Destruct = 2,
			GetSize = 3
		};

		Internal::VTable mVTable{};
		void* mUserFunctor{};
	};

	struct Searchable
	{
		std::string mText{};

		IndexT mIndexOfFirstChild = sNullIndex;
		IndexT mIndexOfLastChild = sNullIndex;
		IndexT mIndexOfParent = sNullIndex;
		IndexT mIndexOfNextSibling = sNullIndex;
	};

	struct Input
	{
		std::vector<Searchable> mEntries{};
		std::vector<float> mBonuses{};
		std::string mUserQuery{};
		float mCutoffStrength = sDefaultCutoffStrength;
		const void* mScorerVTable{};
		size_t mScorerConfigHash{};
	};

	struct ReusableBuffers
	{
		std::vector<float> mScores{};
		std::vector<IndexT> mTempIndices{};
	};

	struct LevenshteinBuffers
	{
		std::vector< IndexT > mRows{};
	};

	struct Output
	{
		std::vector<IndexT> mDisplayOrder{};
		static constexpr IndexT sDisplayEndFlag = static_cast<IndexT>(1) << static_cast<IndexT>(std::numeric_limits<IndexT>::digits - 1);

		static IndexT GetIndex(IndexT displayOrderEntry) { return displayOrderEntry & ~sDisplayEndFlag; }
		static bool IsEnd(IndexT displayOrderEntry) { return (displayOrderEntry & sDisplayEndFlag) != 0; }

		std::string mPreviewText{};
	};

	struct Result
	{
		Input mInput{};
		ReusableBuffers mBuffers{};
		Output mOutput{};
	};

	struct DisplayCallbacks
	{
		Callback mOnDisplayStart{};
		Callback mOnDisplayEnd{};
	};

	struct LocalContext
	{
		ImSearchFlags mFlags{};
		Input mInput{};

		std::vector<DisplayCallbacks> mDisplayCallbacks{};
		std::stack<IndexT> mPushStack{};

		// Used for debugging. We don't need
		// to keep track of the actual stack
		// when the user is not actively searching,
		// so we only track the size to detect
		// push/pop underflows and overflows.
		int mPushStackLevel{};

		Result mResult{};
		bool mHasSubmitted{};
	};

	struct ScoringBeginData;
	struct ScoringData;

	class ImFuzzyScorer final : public ImSearchScorerBase
	{
	public:
		IMSEARCH_API void Begin( const ScoringBeginData& beginData ) override;
		IMSEARCH_API float Score( const ScoringData& scoringData ) override;

	private:
		StrView GetMemoizedTokenisedString( const std::string& original );

		std::unordered_map< std::string, std::string > cachedTokenizedStrings{};
		LevenshteinBuffers levenshteinBuffers{};
		std::string tokenSortedUserQuery{};
		StrView userQuery{};
	};

	using DefaultScorer = ImFuzzyScorer;

	struct ImSearchContext
	{
		std::unordered_map<ImGuiID, LocalContext> mContexts{};
		std::stack<std::reference_wrapper<LocalContext>> mContextStack{};

		std::stack<float> mCutoffStack{};

		DefaultScorer mDefaultScorer{};
		std::stack< std::reference_wrapper< ImSearchScorerBase > > mScorersStack{};

		// Style and Colormaps
		ImSearchStyle                 Style;
		ImVector<ImGuiColorMod>     ColorModifiers;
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

	IMSEARCH_API float GetScore( size_t index );

	IMSEARCH_API size_t GetDisplayOrderEntry( size_t index );
	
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

	IMSEARCH_API std::vector< std::string > SplitTokens( StrView s );

	IMSEARCH_API std::string Join( const std::vector< std::string >& tokens );

	IMSEARCH_API StrView GetStringNeededToCompletePartial( StrView partial, StrView complete );

	IMSEARCH_API std::string MakeTokenisedString( StrView original );

	IMSEARCH_API IndexT LevenshteinDistance( StrView s1, StrView s2, LevenshteinBuffers& buffers );

	IMSEARCH_API float Ratio( StrView s1, StrView s2, LevenshteinBuffers& buffers );

	IMSEARCH_API float PartialRatio( StrView s1, StrView s2, LevenshteinBuffers& buffers );

	// The function used internally to score strings
	IMSEARCH_API float WeightedRatio(
		StrView s1,
		StrView s1Tokenised,
		StrView s2,
		StrView s2Tokenised,
		LevenshteinBuffers& buffers );
}

#endif // #ifndef IMGUI_DISABLE
