#pragma once
#include "imgui.h"
#ifndef IMGUI_DISABLE

#ifndef IMSEARCH_API
#define IMSEARCH_API IMGUI_API
#endif

typedef int ImSearchCol;               // -> enum ImSearchCol_
typedef int ImSearchFlags;				// -> enum ImSearchFlags_     // Flags: for BeginSearch()

enum ImSearchFlags_
{
	ImSearchFlags_None = 0,
	ImSearchFlags_NoTextHighlighting = 1 << 0
};

// Plot styling colors.
enum ImSearchCol_
{
	// item styling colors
	ImSearchCol_TextHighlighted, // All matching substrings are highlighted by default, and will be this colour
	ImSearchCol_TextHighlightedBg, // Background colour of all highlighted text
	ImSearchCol_COUNT
};

// Plot style structure
struct ImSearchStyle
{
	// style colors
	ImVec4  Colors[ImSearchCol_COUNT]; // Array of styling colors. Indexable with ImSearchCol_ enums.

	IMSEARCH_API ImSearchStyle();
};

namespace ImSearch
{
	//-----------------------------------------------------------------------------
	// [SECTION] Contexts
	//-----------------------------------------------------------------------------

	struct ImSearchContext;

	// Creates a new ImSearch context. Call this after ImGui::CreateContext.
	IMSEARCH_API ImSearchContext* CreateContext();

	// Destroys an ImSearch context. Call this before ImGui::DestroyContext. nullptr = destroy current context
	IMSEARCH_API void DestroyContext(ImSearchContext* ctx = nullptr);

	// Returns the current context. nullptr if not context has been set.
	IMSEARCH_API ImSearchContext* GetCurrentContext();

	// Sets the current context. 
	IMSEARCH_API void SetCurrentContext(ImSearchContext* ctx);

	//-----------------------------------------------------------------------------
	// [SECTION] Begin/End Search contexts
	//-----------------------------------------------------------------------------

	// Starts a searching context. If this function returns true, EndSearch() MUST
	// be called! You are encouraged to use the following convention:
	//
	//	if (BeginSearch())
	//	{
	//		SearchBar();
	//
	//		ImSearch::SearchableItem("Hello world!",
	//			[](const char* str)
	//			{
	//				ImGui::Button(str);
	//			});
	//
	//		...
	//
	//		EndSearch();
	//	}
	//
	// See imsearch_demo.cpp for more examples.
	// 
	// Important notes:
	//
	// - BeginSearch must be unique to the current ImGui ID scope, having multiple
	//   calls to BeginSearch leads to ID collisions. If you need to avoid ID
	//   collisions, use ImGui::PushId
	IMSEARCH_API bool BeginSearch(ImSearchFlags flags = 0);

	// Only call EndSearch() if BeginSearch() returns true! Typically called at the end
	// of an if statement conditioned on BeginSearch(). See example above.
	// Calls Submit, if Submit was not already explicitly called by the user.
	// See documentation for Submit below.
	IMSEARCH_API void EndSearch();

	// ImSearch is free to invoke your callbacks anywhere between you submitting them,
	// and you calling EndSearch. Sometimes you need more control over when the callbacks
	// are invoked by ImSearch, which is what Submit is for. 
	//
	// For example, when you want the callbacks to be invoked within an ImGui child window:
	//
	//	if (ImSearch::BeginSearch())
	//	{
	//		ImSearch::SearchBar();
	//	
	//		if (ImGui::BeginChild("Submissions", {}, ImGuiChildFlags_Borders))
	//		{
	//			ImSearch::SearchableItem("Hello world!",
	//				[](const char* str)
	//				{
	//					ImGui::Button(str);
	//				});
	//	
	//			// Call Submit explicitly; all the callbacks
	//			// will be invoked through submit. If we
	//			// had waited for EndSearch to do this for us,
	//			// the callbacks would've been invoked after
	//			// ImGui::EndChild, leaving our searchables
	//			// to be displayed outside of the child window.
	//			ImSearch::Submit();
	//		} ImGui::EndChild();
	//	
	//		ImSearch::EndSearch();
	//	}
	IMSEARCH_API void Submit();

	//-----------------------------------------------------------------------------
	// [SECTION] Submitting Searchables
	//-----------------------------------------------------------------------------

	// Add a searchable with a callback, wrapping some ImGui function calls, for example:
	// 
	//	ImSearch::SearchableItem("Hello world!",
	//		[](const char* str)
	//		{
	//			ImGui::Button(str);
	//		});
	//
	// Note that callbacks are called in order of relevancy, or maybe not even called at all,
	// if they are not relevant. ImSearch is free to invoke your callbacks anywhere between you
	// submitting them, and you calling EndSearch or Submit. The callback may have data
	// associated with (e.g., lambda captures). Make sure that your callback object
	// is not referencing anything that will be out of scope by then. For more information, see
	// 'How do callbacks work?' in imsearch_demo.cpp.
	//
	// Callback is an object or function pointer with a function of the form: void Func(const char* name).
	template<typename T>
	void SearchableItem(const char* name, T&& callback);

	// Push a searchable with a callback, wrapping some ImGui function calls.
	// If this function returns true, PopSearchable() MUST
	// be called! You are encouraged to use the following convention:
	//
	// if (PushSearchable("Hello world!", [](const char* name) { return ImGui::TreeNode(name); })
	// {
	//		PopSearchable([](){ ImGui::TreePop(); });
	// }
	//
	// The provided callback function should return true if the 'children' should also be
	// displayed, similar to ImGui's TreeNodes.
	//
	// Callback is an object or function pointer with a function of the form: bool Func(const char* name).
	//
	// Note that callbacks are called in order of relevancy, or maybe not even called at all,
	// if they are not relevant. ImSearch is free to invoke your callbacks anywhere between you
	// submitting them, and you calling EndSearch or Submit. The callback may have data
	// associated with (e.g., lambda captures). Make sure that your callback object
	// is not referencing anything that will be out of scope by then. For more information, see
	// 'How do callbacks work?' in imsearch_demo.cpp.
	template<typename T>
	bool PushSearchable(const char* name, T&& callback);

	// Only call PopSearchable() if PushSearchable() returns true! Typically called at the end
	// of an if statement conditioned on PushSearchable(). See example above PushSearchable.
	IMSEARCH_API void PopSearchable();

	// Only call PopSearchable() if PushSearchable() returns true! Typically called at the end
	// of an if statement conditioned on PushSearchable(). 
	// You can use a callback for wrapping all the ImGui calls needed for 'ending' your widget,
	// a common example being `ImGui::TreePop()`, see example above PushSearchable.
	//
	// Callback is an object or function pointer with a function of the form: void Func().
	template<typename T>
	void PopSearchable(T&& callback);

	//-----------------------------------------------------------------------------
	// [SECTION] Modifiers
	//-----------------------------------------------------------------------------

	// Anything that has a relevancy score below the cutoff strength 
	// is not displayed to the user. Note that the relevancy of items 
	// is within the range of 0.0f to 1.0f. (unless you are using SetRelevancyBonus).
	// 
	// The default cut off strength is sDefaultCutoffStrength (see imsearch_internal.h).
	IMSEARCH_API void PushCutoffStrength(float value);

	IMSEARCH_API void PopCutoffStrength();

	// You can artificially increase the relevancy for items you think might
	// be more likely to be what the user is looking for.
	//
	// You could, for example, give priority to more commonly referenced functions:
	//
	//	if (ImSearch::PushSearchable(func.name, &DisplayFuncWidget))
	//	{
	//		float frequency = func.timesUsedInCodebase / gTotalFunctionsUsedInCodeBase;
	//		ImSearch::SetRelevancyBonus(frequency);
	//		ImSearch::PopSearchable();
	//	}
	//
	// ImSearch places no restrictions on the range of your provided bonus,
	// but keep in mind the 'default' relevancy of items, as scored by ImSearch,
	// is within the range of 0.0f to 1.0f. Normalization is encouraged, to avoid
	// your bonus dwarfing the similarity score of the text.
	IMSEARCH_API void SetRelevancyBonus(float bonus);

	// You can add synonyms using the following syntax: 
	//
	//	if (ImSearch::PushSearchable("Function", selectableCallback))
	//	{
	//		ImSearch::AddSynonym("Method");
	//		ImSearch::AddSynonym("Procedure");
	//
	//		ImSearch::PopSearchable();
	//	}
	//
	IMSEARCH_API void AddSynonym(const char* synonym);

	//-----------------------------------------------------------------------------
	// [SECTION] Searchbars
	//-----------------------------------------------------------------------------

	// Shows the default searchbar. Usually placed right after BeginSearch, or
	// right after calling Submit.
	IMSEARCH_API void SearchBar(const char* hint = "Search");

	// API for setting the user query, the text that the user has typed
	// and is currently searching for. Used for making custom searchbars.
	IMSEARCH_API void SetUserQuery(const char* query);

	// Will return the text that the user has typed
	// and is currently searching for.
	IMSEARCH_API const char* GetUserQuery();

	//-----------------------------------------------------------------------------
	// [SECTION] Styling
	//-----------------------------------------------------------------------------

	// Like ImGui, all style colors are stored in indexable array in ImSearchStyle. 
	// You can permanently modify these values through GetStyle().Colors, or 
	// temporarily modify them with Push/Pop functions below.

	IMSEARCH_API ImSearchStyle& GetStyle();

	IMSEARCH_API ImU32 GetColorU32(ImSearchCol idx, float alpha_mul = 1.0f);
	IMSEARCH_API const ImVec4& GetStyleColorVec4(ImSearchCol idx);

	// Use PushStyleX to temporarily modify your ImSearchStyle. The modification
	// will last until the matching call to PopStyleX. You MUST call a pop for
	// every push, otherwise you will leak memory! This behaves just like ImGui.

	// Temporarily modify a style color. Don't forget to call PopStyleColor!
	IMSEARCH_API void PushStyleColor(ImSearchCol idx, ImU32 col);
	IMSEARCH_API void PushStyleColor(ImSearchCol idx, const ImVec4& col);

	// Undo temporary style color modification(s). Undo multiple pushes at once by increasing count.
	IMSEARCH_API void PopStyleColor(int count = 1);

	//-----------------------------------------------------------------------------
	// [SECTION] Scorers
	//-----------------------------------------------------------------------------

	// A scorer decides how relevant each searchable is to the user's query.
	// By default, ImSearch uses its own fuzzy scorer. You can replace it with
	// your own by deriving from ImSearchScorerBase and using PushScorer/PopScorer.

	struct ScoringBeginData
	{
		// String is guaranteed to stay alive until ImSearchScorerBase::End is called
		// Not guaranteed to be null-terminated, use userQueryLen.
		const char* userQuery{};
		size_t userQueryLen{};
	};

	struct ScoringData
	{
		// The text of the searchable or synonym being scored. 
		// Not guaranteed to be null-terminated, use textLen.
		const char* text{};
		size_t textLen{};
	};

	// Base class for custom scorers, can see PushScorer and PopScorer.
	class ImSearchScorerBase
	{
	public:
		virtual ~ImSearchScorerBase() = default;

		// Called before any calls to Score. Use this to preprocess the user's
		// query, so you don't have to do so for every searchable.
		virtual void Begin( const ScoringBeginData& beginData )
		{
			( void )beginData;
		}

		// Called once for every searchable and synonym, only when results need updating.
		// Expected to return a value between 0.0 and 1.0f (inclusive).
		virtual float Score( const ScoringData& scoringData ) = 0;

		// Called after the last call to Score.
		virtual void End()
		{
		}

		// Returns a hash of any settings that affect the scores this scorer returns.
		// ImSearch rescores all searchables when this value changes, so include
		// everything that changes Score's output for the same query and text.
		// The default of 0 is fine for scorers that have no settings.
		virtual size_t GetConfigurationHash()
		{
			return 0;
		}
	};

	// Replaces the default scorer until the matching call to PopScorer.
	// The scorer is used when the results are scored, which happens in Submit,
	// or in EndSearch if you did not call Submit yourself. Only pop it after that:
	//
	//	static MyScorer myScorer{};
	//	ImSearch::PushScorer(myScorer);
	//
	//	if (ImSearch::BeginSearch())
	//	{
	//		...
	//
	//		ImSearch::EndSearch();
	//	}
	//
	//	ImSearch::PopScorer();
	//
	// ImSearch only stores a reference to your scorer, so make sure it is
	// still alive until it is popped. See imsearch_demo.cpp for an example scorer.
	IMSEARCH_API void PushScorer( ImSearchScorerBase& scorer );

	// Undo PushScorer. Undo multiple pushes at once by increasing count.
	IMSEARCH_API void PopScorer( int count = 1 );

	//-----------------------------------------------------------------------------
	// [SECTION] Demo
	//-----------------------------------------------------------------------------

	// Shows the ImSearch demo window (add imsearch_demo.cpp to your sources!)
	IMSEARCH_API void ShowDemoWindow(bool* p_open = nullptr);

	//-----------------------------------------------------------------------------
	// [SECTION] Internal
	//-----------------------------------------------------------------------------

	// End of public API!
	// Starting from here until the end of the file,
	// forwards compatibility is not guaranteed!

	namespace Internal
	{
		using VTable = bool(*)(int mode, void* ptr1, void* ptr2);

		IMSEARCH_API bool PushSearchable(const char* name, void* callback, VTable vTable);
		IMSEARCH_API void PopSearchable(void* callback, VTable vTable);

		template<class T> struct remove_reference { typedef T type; };
		template<class T> struct remove_reference<T&> { typedef T type; };
		template<class T> struct remove_reference<T&&> { typedef T type; };
		template<class T> struct remove_const { typedef T type; };
		template<class T> struct remove_const<const T> { typedef T type; };
		template<class T> struct remove_cvref { typedef typename remove_const<typename remove_reference<T>::type>::type type; };
	}
}

template <typename T>
void ImSearch::SearchableItem(const char* name, T&& callback)
{
	using TNonRef = typename Internal::remove_cvref<T>::type;

	struct CallbackWrapper
	{
		TNonRef mUserCallback;

		bool operator()(const char* name) const
		{
			(void)mUserCallback(name);
			return false;
		}
	};

	if (PushSearchable(name, CallbackWrapper{ static_cast<decltype(callback)>(callback) }))
	{
		PopSearchable();
	}
}

template<typename T>
bool ImSearch::PushSearchable(const char* name, T&& callback)
{
	using TNonRef = typename Internal::remove_cvref<T>::type;
	TNonRef moveable{ static_cast<decltype(callback)>(callback) };
	return Internal::PushSearchable(
		name,
		&moveable,
		+[](int mode, void* ptr1, void* ptr2) -> bool
		{
			switch (mode)
			{
			case 0: // Invoke
			{
				TNonRef* func = static_cast<TNonRef*>(ptr1);
				const char* nameArg = static_cast<const char*>(ptr2);
				return (*func)(nameArg);
			}
			case 1: // Move-construct
			{
				TNonRef* src = static_cast<TNonRef*>(ptr1);
				TNonRef* dst = static_cast<TNonRef*>(ptr2);
				new(dst)TNonRef(static_cast<TNonRef&&>(*src));
				return true;
			}
			case 2: // Destructor
			{
				TNonRef* src = static_cast<TNonRef*>(ptr1);
				src->~TNonRef();
				return true;
			}
			case 3: // Get size
			{
				int& ret = *static_cast<int*>(ptr1);
				ret = sizeof(TNonRef);
				return true;
			}
			default:
				return false;
			}
		});
}

template<typename T>
void ImSearch::PopSearchable(T&& callback)
{
	using TNonRef = typename Internal::remove_cvref<T>::type;
	TNonRef moveable{ static_cast<decltype(callback)>(callback) };
	Internal::PopSearchable(
		&moveable,
		+[](int mode, void* ptr1, void* ptr2)
		{
			switch (mode)
			{
			case 0: // Invoke
			{
				TNonRef* func = static_cast<TNonRef*>(ptr1);
				(*func)();
				return true;
			}
			case 1: // Move-construct
			{
				TNonRef* src = static_cast<TNonRef*>(ptr1);
				TNonRef* dst = static_cast<TNonRef*>(ptr2);
				new(dst)TNonRef(static_cast<TNonRef&&>(*src));
				return true;
			}
			case 2: // Destructor
			{
				TNonRef* src = static_cast<TNonRef*>(ptr1);
				src->~TNonRef();
				return true;
			}
			case 3: // Get size
			{
				int& ret = *static_cast<int*>(ptr1);
				ret = sizeof(TNonRef);
				return true;
			}
			default:
				return false;
			}
		});
}

#endif // #ifndef IMGUI_DISABLE
