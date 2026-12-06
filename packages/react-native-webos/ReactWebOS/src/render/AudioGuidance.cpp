#include "AudioGuidance.h"
#include <react/renderer/components/text/ParagraphShadowNode.h>
#include <react/renderer/components/view/ViewProps.h>
#include <react/renderer/components/view/accessibilityPropsConversions.h>
#include <react/renderer/core/ConcreteState.h>
#include <array>
#include <atomic>
#include <cstring>
#include <vector>
#include <utility>

using namespace facebook::react;

namespace rnwebos {

namespace {

// English word -> de, fr, es, it, pt, nl, ko, ja
const char* const kLanguages[] = {"de", "fr", "es", "it", "pt", "nl", "ko", "ja"};
const std::vector<std::pair<std::string, std::array<const char*, 8>>> kWords = {
    {"button", {"Schaltfläche", "bouton", "botón", "pulsante", "botão", "knop", "버튼", "ボタン"}},
    {"toggle button", {"Umschaltfläche", "bouton bascule", "botón de alternancia", "pulsante di attivazione", "botão de alternância", "schakelknop", "토글 버튼", "トグルボタン"}},
    {"link", {"Link", "lien", "enlace", "link", "link", "link", "링크", "リンク"}},
    {"checkbox", {"Kontrollkästchen", "case à cocher", "casilla de verificación", "casella di controllo", "caixa de seleção", "selectievakje", "체크박스", "チェックボックス"}},
    {"radio button", {"Optionsfeld", "bouton radio", "botón de opción", "pulsante di opzione", "botão de opção", "keuzerondje", "라디오 버튼", "ラジオボタン"}},
    {"switch", {"Schalter", "interrupteur", "interruptor", "interruttore", "interruptor", "schakelaar", "스위치", "スイッチ"}},
    {"tab", {"Tab", "onglet", "pestaña", "scheda", "guia", "tabblad", "탭", "タブ"}},
    {"heading", {"Überschrift", "titre", "encabezado", "intestazione", "título", "kop", "제목", "見出し"}},
    {"image", {"Bild", "image", "imagen", "immagine", "imagem", "afbeelding", "이미지", "画像"}},
    {"menu item", {"Menüeintrag", "élément de menu", "elemento de menú", "voce di menu", "item de menu", "menu-item", "메뉴 항목", "メニュー項目"}},
    {"slider", {"Schieberegler", "curseur", "control deslizante", "dispositivo di scorrimento", "controle deslizante", "schuifregelaar", "슬라이더", "スライダー"}},
    {"search field", {"Suchfeld", "champ de recherche", "campo de búsqueda", "campo di ricerca", "campo de pesquisa", "zoekveld", "검색 필드", "検索フィールド"}},
    {"combo box", {"Kombinationsfeld", "zone de liste déroulante", "cuadro combinado", "casella combinata", "caixa de combinação", "keuzelijst met invoervak", "콤보 상자", "コンボボックス"}},
    {"drop-down list", {"Dropdown-Liste", "liste déroulante", "lista desplegable", "elenco a discesa", "lista suspensa", "vervolgkeuzelijst", "드롭다운 목록", "ドロップダウンリスト"}},
    {"progress bar", {"Fortschrittsanzeige", "barre de progression", "barra de progreso", "barra di avanzamento", "barra de progresso", "voortgangsbalk", "진행률 표시줄", "プログレスバー"}},
    {"spin button", {"Drehfeld", "bouton fléché", "botón de número", "pulsante di selezione", "botão giratório", "draaiknop", "스핀 버튼", "スピンボタン"}},
    {"option", {"Option", "option", "opción", "opzione", "opção", "optie", "옵션", "オプション"}},
    {"key", {"Taste", "touche", "tecla", "tasto", "tecla", "toets", "키", "キー"}},
    {"alert", {"Warnung", "alerte", "alerta", "avviso", "alerta", "waarschuwing", "알림", "アラート"}},
    {"timer", {"Timer", "minuteur", "temporizador", "timer", "temporizador", "timer", "타이머", "タイマー"}},
    {"disabled", {"deaktiviert", "désactivé", "desactivado", "disattivato", "desativado", "uitgeschakeld", "사용 안 함", "無効"}},
    {"selected", {"ausgewählt", "sélectionné", "seleccionado", "selezionato", "selecionado", "geselecteerd", "선택됨", "選択済み"}},
    {"checked", {"aktiviert", "coché", "marcado", "spuntato", "marcado", "aangevinkt", "체크됨", "チェック済み"}},
    {"not checked", {"nicht aktiviert", "non coché", "no marcado", "non spuntato", "não marcado", "niet aangevinkt", "체크 안 됨", "未チェック"}},
    {"partially checked", {"teilweise aktiviert", "partiellement coché", "marcado parcialmente", "spuntato parzialmente", "parcialmente marcado", "gedeeltelijk aangevinkt", "부분 체크됨", "一部チェック済み"}},
    {"expanded", {"erweitert", "développé", "expandido", "espanso", "expandido", "uitgevouwen", "펼쳐짐", "展開"}},
    {"collapsed", {"reduziert", "réduit", "contraído", "compresso", "recolhido", "samengevouwen", "접힘", "折りたたみ"}},
    {"busy", {"beschäftigt", "occupé", "ocupado", "occupato", "ocupado", "bezig", "사용 중", "ビジー"}},
    {"text field", {"Textfeld", "champ de texte", "campo de texto", "campo di testo", "campo de texto", "tekstveld", "텍스트 필드", "テキストフィールド"}},
    {"password field", {"Passwortfeld", "champ de mot de passe", "campo de contraseña", "campo password", "campo de senha", "wachtwoordveld", "비밀번호 필드", "パスワードフィールド"}},
};
std::atomic<int> g_language{-1}; // index into kLanguages, -1: English

// "7 of 10" in the language
std::string valueOf(int now, int max) {
  const std::string n = std::to_string(now), m = std::to_string(max);
  switch (g_language.load()) {
    case 0: return n + " von " + m;
    case 1: return n + " sur " + m;
    case 2: case 4: return n + " de " + m;
    case 3: return n + " di " + m;
    case 5: return n + " van " + m;
    case 6: return m + " 중 " + n;
    case 7: return n + "/" + m; // read "m分のn"
    default: return n + " of " + m;
  }
}

const ViewProps* viewProps(const HostView& v) {
  return v.view.props ? static_cast<const ViewProps*>(v.view.props.get()) : nullptr;
}

bool hidden(const ViewProps& p) {
  return p.accessibilityElementsHidden || p.importantForAccessibility == ImportantForAccessibility::NoHideDescendants;
}

std::string trim(std::string s) {
  size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
  if (a == std::string::npos) return {};
  s = s.substr(a, b - a + 1);
  for (char& c : s) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
  return s;
}

void append(std::string& out, const std::string& part) {
  std::string t = trim(part);
  if (t.empty()) return;
  if (!out.empty()) out += ", ";
  out += t;
}

// the text and labels inside a view (its own label stands for all of it)
void collectText(const ViewTree& tree, const HostView& node, std::string& out, int depth = 0) {
  const ViewProps* p = viewProps(node);
  if (!p || depth > 64 || hidden(*p)) return;
  if (!p->accessibilityLabel.empty()) { append(out, p->accessibilityLabel); return; }
  if (node.view.state && std::strcmp(node.view.componentName, "Paragraph") == 0) {
    auto state = std::static_pointer_cast<const ConcreteState<ParagraphState>>(node.view.state);
    append(out, state->getData().attributedString.getString());
    return;
  }
  for (Tag t : node.children)
    if (const HostView* c = tree.find(t)) collectText(tree, *c, out, depth + 1);
}

// role (the newer `role` first) -> the word spoken; nothing for roles that only group or lay out
const char* roleWordEn(const ViewProps& p) {
  static const std::pair<const char*, const char*> kRoles[] = {
      {"button", "button"}, {"imagebutton", "button"}, {"togglebutton", "toggle button"},
      {"link", "link"}, {"checkbox", "checkbox"}, {"radio", "radio button"}, {"switch", "switch"},
      {"tab", "tab"}, {"header", "heading"}, {"heading", "heading"}, {"image", "image"}, {"img", "image"},
      {"menuitem", "menu item"}, {"adjustable", "slider"}, {"slider", "slider"}, {"search", "search field"},
      {"searchbox", "search field"}, {"combobox", "combo box"}, {"dropdownlist", "drop-down list"},
      {"progressbar", "progress bar"}, {"spinbutton", "spin button"}, {"option", "option"},
      {"keyboardkey", "key"}, {"alert", "alert"}, {"timer", "timer"},
  };
  std::string role = p.role != Role::None ? toString(p.role) : p.accessibilityRole;
  for (const auto& [name, word] : kRoles)
    if (role == name) return word;
  return nullptr;
}

} // namespace

namespace {

void appendState(std::string& out, const ViewProps& p) {
  const auto& s = p.accessibilityState;
  if (!s) return;
  if (s->disabled) append(out, speechWord("disabled"));
  if (s->selected) append(out, speechWord("selected"));
  if (s->checked == AccessibilityState::Checked) append(out, speechWord("checked"));
  else if (s->checked == AccessibilityState::Unchecked) append(out, speechWord("not checked"));
  else if (s->checked == AccessibilityState::Mixed) append(out, speechWord("partially checked"));
  if (s->expanded) append(out, speechWord(*s->expanded ? "expanded" : "collapsed"));
  if (s->busy) append(out, speechWord("busy"));
}

} // namespace

void setSpeechLanguage(const std::string& locale) {
  std::string lang = locale.substr(0, locale.find_first_of("-_"));
  int found = -1;
  for (int i = 0; i < int(std::size(kLanguages)); ++i)
    if (lang == kLanguages[i]) found = i;
  g_language = found;
}

std::string speechWord(const std::string& english) {
  int l = g_language;
  if (l >= 0)
    for (const auto& [en, words] : kWords)
      if (en == english) return words[size_t(l)];
  return english;
}

namespace {
// accessibilityLabelledBy / aria-labelledby: the text of the views with those nativeIDs, in order
void appendLabelledBy(const ViewTree& tree, const ViewProps& p, std::string& out) {
  for (const auto& id : p.accessibilityLabelledBy.value) {
    if (id.empty()) continue;
    for (const auto& [t, v] : tree.views()) {
      const ViewProps* q = viewProps(v);
      if (q && q->nativeId == id) { collectText(tree, v, out); break; }
    }
  }
}

void appendValue(const ViewProps& p, std::string& out) {
  const auto& v = p.accessibilityValue;
  if (v.text && !v.text->empty()) append(out, *v.text);
  else if (v.now) append(out, v.max ? valueOf(*v.now, *v.max) : std::to_string(*v.now));
}
} // namespace

std::string contentForSpeech(const ViewTree& tree, Tag tag) {
  const HostView* node = tree.find(tag);
  const ViewProps* p = node ? viewProps(*node) : nullptr;
  if (!p) return {};
  std::string out;
  if (p->accessibilityLabel.empty()) appendLabelledBy(tree, *p, out);
  collectText(tree, *node, out);
  appendValue(*p, out);
  return out;
}

std::string describeForSpeech(const ViewTree& tree, Tag tag) {
  const HostView* node = tree.find(tag);
  const ViewProps* p = node ? viewProps(*node) : nullptr;
  if (!p) return {};
  std::string out = contentForSpeech(tree, tag);
  if (const char* role = roleWordEn(*p)) append(out, speechWord(role));
  appendState(out, *p);
  append(out, p->accessibilityHint);
  return out;
}

std::string textForSpeech(const ViewTree& tree, Tag tag) {
  const HostView* node = tree.find(tag);
  std::string out;
  if (node) collectText(tree, *node, out);
  return out;
}

std::string stateForSpeech(const ViewTree& tree, Tag tag) {
  const HostView* node = tree.find(tag);
  const ViewProps* p = node ? viewProps(*node) : nullptr;
  std::string out;
  if (p) appendState(out, *p);
  return out;
}

} // namespace rnwebos
