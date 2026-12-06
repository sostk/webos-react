// Audio Guidance: what the TV says about the focused view, as LG's own apps do while the TV's
// Audio Guidance (Settings > Accessibility) is on, and as TalkBack would on Android:
//   label  its accessibilityLabel, else the text and labels inside it (in tree order; hidden
//          subtrees left out: accessibilityElementsHidden, importantForAccessibility
//          "no-hide-descendants")
//   value  accessibilityValue's text, else its now (of max)
//   role   role / accessibilityRole, as a word ("button", "checkbox", ...)
//   state  disabled, selected, checked / not checked / partially checked, expanded / collapsed,
//          busy
//   hint   accessibilityHint
// joined with ", ". Role and state words follow the TV's menu language (setSpeechLanguage) for
// English, German, French, Spanish, Italian, Portuguese, Dutch, Korean and Japanese; English for
// the others.
#pragma once
#include "ViewTree.h"
#include <string>

namespace rnwebos {

// The TV's menu language (BCP 47, e.g. "de-DE"; localeInfo's UI locale)
void setSpeechLanguage(const std::string& locale);
// An English role or state word in that language ("button" -> "Schaltfläche")
std::string speechWord(const std::string& english);

std::string describeForSpeech(const ViewTree& tree, facebook::react::Tag tag);
// Its state words alone ("checked", "selected", ...): said again when they change while it has
// focus (OK on a checkbox), as TalkBack does.
std::string stateForSpeech(const ViewTree& tree, facebook::react::Tag tag);
// What a view says before its role and state: the labels it names (accessibilityLabelledBy),
// its label or text, and its value. A change of it under focus is said.
std::string contentForSpeech(const ViewTree& tree, facebook::react::Tag tag);
// The text of a view (its label, else the text and labels inside it): what a live region
// (accessibilityLiveRegion / aria-live) says when it changes.
std::string textForSpeech(const ViewTree& tree, facebook::react::Tag tag);

} // namespace rnwebos
