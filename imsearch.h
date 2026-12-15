#pragma once
#include "imgui.h"
#ifndef IMGUI_DISABLE

#ifndef IMSEARCH_API
#define IMSEARCH_API IMGUI_API
#endif

typedef int ImSearchCol;               // -> enum ImSearchCol_
typedef int ImSearchFlags;				// -> enum ImSearchFlags_     // Flags: for BeginSearch()
typedef int ImSearchBarFlags;			// -> enum ImSearchBarFlags_  // Flags: for SearchBar()

enum ImSearchFlags_
{
	ImSearchFlags_None = 0,
	ImSearchFlags_NoTextHighlighting = 1 << 0,

	// Only invoke the callbacks of the results that are visible, like ImGuiListClipper.
	// Every searchable is still submitted, whether the user is searching or not.
	// This can be used to clip trees: there is no need to flatten the tree yourself.
	// For lists, see ImSearchListClipper, which also skips submitting items that are not visible.
	ImSearchFlags_UseClipper = 1 << 1,

	// Don't open tree nodes while searching, and keep their IDs the same whether or not the user is searching.
	// Use this when you manage the open/closed state of your tree nodes yourself.
	ImSearchFlags_NoAutoOpenDuringSearch = 1 << 2,
};

enum ImSearchBarFlags_
{
	ImSearchBarFlags_None = 0,

	// By default, SearchBar takes keyboard focus and clears the query when its window appears,
	// but only if the window is a popup or inside one, such as a combo or a menu.
	// Use these flags to change that for one of the two, regardless of the window.
	// For example, a combo whose query is saved in your settings can pass ImSearchBarFlags_NoClearOnAppear,
	// and a regular window that is opened only to search can pass ImSearchBarFlags_FocusOnAppear.
	ImSearchBarFlags_FocusOnAppear = 1 << 0,
	ImSearchBarFlags_NoFocusOnAppear = 1 << 1,
	ImSearchBarFlags_ClearOnAppear = 1 << 2,
	ImSearchBarFlags_NoClearOnAppear = 1 << 3,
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
	// right after calling Submit. Ctrl+F focuses it. When its window appears,
	// it may take keyboard focus and clear the query, see ImSearchBarFlags_FocusOnAppear.
	// Returns true if the user edited the query, either by typing or hitting the clear button.
	IMSEARCH_API bool SearchBar(const char* hint = "Search", ImSearchBarFlags flags = 0);

	// API for setting the user query, the text that the user has typed
	// and is currently searching for. Used for making custom searchbars.
	IMSEARCH_API void SetUserQuery(const char* query);

	// Will return the text that the user has typed
	// and is currently searching for.
	IMSEARCH_API const char* GetUserQuery();

	// Returns true if the user query is not empty.
	IMSEARCH_API bool IsUserSearching();

	//-----------------------------------------------------------------------------
	// [SECTION] Highlighting
	//-----------------------------------------------------------------------------

	// Highlights all occurrences of textToHighlight in the text drawn to the current
	// window, and the child windows that began in it, between BeginHighlightZone and
	// EndHighlightZone. Can be called outside of BeginSearch/EndSearch as well.
	// ImSearch already highlights the text drawn by your searchables, including in tables
	// and child windows, so you only need to call BeginHighlightZone yourself for text
	// that is not drawn by a searchable, for example a totals row below a table:
	//
	//	if (ImSearch::BeginSearch())
	//	{
	//		ImSearch::SearchBar();
	//
	//		if (ImGui::BeginTable("Table", 2))
	//		{
	//			// Submit your rows here
	//			ImSearch::Submit();
	//
	//			ImSearch::BeginHighlightZone(ImSearch::GetUserQuery());
	//			// Draw your totals row here
	//			ImSearch::EndHighlightZone();
	//
	//			ImGui::EndTable();
	//		}
	//
	//		ImSearch::EndSearch();
	//	}
	IMSEARCH_API void BeginHighlightZone(const char* textToHighlight);

	// Ends the zone started by BeginHighlightZone. Must be called in the same
	// window as BeginHighlightZone.
	IMSEARCH_API void EndHighlightZone();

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
		// Guaranteed to be null-terminated.
		const char* UserQuery{};
		size_t UserQueryLen{};
	};

	struct ScoringData
	{
		// The text of the searchable or synonym being scored.
		// Not guaranteed to be null-terminated, always use TextLen.
		// Does not include '##' and anything after it, like ImGui labels.
		const char* Text{};
		size_t TextLen{};
	};

	// Base class for custom scorers, can see PushScorer and PopScorer.
	class ImSearchScorerBase
	{
	public:
		virtual ~ImSearchScorerBase() = default;

		// Called before any calls to Score. Use this to preprocess the user's
		// query, so you don't have to do so for every searchable.
		virtual void Begin(const ScoringBeginData& beginData)
		{
			(void)beginData;
		}

		// Called once for every searchable and synonym, only when results need updating.
		// Expected to return a value between 0.0 and 1.0f (inclusive).
		virtual float Score(const ScoringData& scoringData) = 0;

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
	IMSEARCH_API void PushScorer(ImSearchScorerBase& scorer);

	// Undo PushScorer. Undo multiple pushes at once by increasing count.
	IMSEARCH_API void PopScorer(int count = 1);

	//-----------------------------------------------------------------------------
	// [SECTION] List Clippers
	//-----------------------------------------------------------------------------

	// Works like ImGuiListClipper. When the user is not searching, only the visible
	// items have to be submitted. When the user is searching, every item is submitted,
	// because ImSearch needs their text to find the best matches, but only the callbacks
	// of the visible results are invoked.
	//
	// Like ImGuiListClipper, every item must have the same height, so it is meant for lists.
	// To clip a tree, or items that are hard to index, submit everything yourself and pass
	// ImSearchFlags_UseClipper to BeginSearch instead.
	//
	// Use it between BeginSearch and EndSearch, inside the window that should be clipped.
	// The clipper submits the results for you, so it must be the last thing submitting
	// searchables before EndSearch, and there can only be one clipper per search.
	//
	//	if (ImSearch::BeginSearch())
	//	{
	//		ImSearch::SearchBar();
	//
	//		if (ImGui::BeginChild("Submissions", {}, ImGuiChildFlags_Borders))
	//		{
	//			ImSearch::ImSearchListClipper clipper{};
	//			clipper.Begin(1000);
	//
	//			while (clipper.Step())
	//			{
	//				for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
	//				{
	//					ImSearch::SearchableItem(names[i],
	//						[](const char* str)
	//						{
	//							ImGui::Selectable(str);
	//						});
	//				}
	//			}
	//		} ImGui::EndChild();
	//
	//		ImSearch::EndSearch();
	//	}
	struct ImSearchListClipper
	{
		int DisplayStart{};
		int DisplayEnd{};

		int ItemsCount{}; // Internal
		ImGuiListClipper Clipper{}; // Internal

		// Must be called between BeginSearch and EndSearch, before Submit.
		IMSEARCH_API void Begin(int items_count, float items_height = -1.0f);

		// Submits the results, see Submit. Automatically called on the last call of Step() that returns false,
		// so you only need to call it yourself if you stop calling Step() early. Calling it again does nothing.
		IMSEARCH_API void End();

		// Call until it returns false. The DisplayStart/DisplayEnd fields will be set and you can process/draw those items.
		IMSEARCH_API bool Step();
	};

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
		struct CallbackBase
		{
			virtual ~CallbackBase() = default;

			virtual void GetSizeAndAlignment(int& size, int& align) const = 0;
			virtual void MoveTo(void* newAddress) = 0;
		};

		struct PushCallback : CallbackBase
		{
			virtual bool Push(const char* name) = 0;
		};

		struct PopCallback : CallbackBase
		{
			virtual void Pop() = 0;
		};

		IMSEARCH_API bool PushSearchable(PushCallback* callback, const char* name);
		IMSEARCH_API void PopSearchable(PopCallback* callback);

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
		TNonRef UserCallback;

		bool operator()(const char* name)
		{
			(void)UserCallback(name);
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

	struct Wrapper final : Internal::PushCallback
	{
		Wrapper(T&& f) :
			Functor(static_cast<T&&>(f))
		{
		}

		void GetSizeAndAlignment(int& size, int& align) const override
		{
			size = sizeof(Wrapper);
			align = alignof(Wrapper);
		}

		void MoveTo(void* newAddress) override
		{
			new (newAddress) Wrapper(static_cast<Wrapper&&>(*this));
		}

		bool Push(const char* name) override
		{
			return Functor(name);
		}

		TNonRef Functor;
	} moveableCallback(static_cast<T&&>(callback));

	return Internal::PushSearchable(&moveableCallback, name);
}

template<typename T>
void ImSearch::PopSearchable(T&& callback)
{
	using TNonRef = typename Internal::remove_cvref<T>::type;

	struct Wrapper final : Internal::PopCallback
	{
		Wrapper(T&& f) :
			Functor(static_cast<T&&>(f))
		{
		}

		void GetSizeAndAlignment(int& size, int& align) const override
		{
			size = sizeof(Wrapper);
			align = alignof(Wrapper);
		}

		void MoveTo(void* newAddress) override
		{
			new (newAddress) Wrapper(static_cast<Wrapper&&>(*this));
		}

		void Pop() override
		{
			(void)Functor();
		}

		TNonRef Functor;
	} moveableCallback(static_cast<T&&>(callback));

	Internal::PopSearchable(&moveableCallback);
}

#endif // #ifndef IMGUI_DISABLE
