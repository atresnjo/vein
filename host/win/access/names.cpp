// What elements are called where UI Automation has no name of its own that fits, in the languages of vein/own.blood and
// in Windows' words.
#include "tree.h"

namespace vein::access {

enum { SWITCH, SEARCH_BOX, HEADING, DIALOG_, ALERT_DIALOG_, ALERT_, STATUS_, TAB_PANEL_, RADIO_GROUP_, NAMES };
// English, Japanese, Simplified and Traditional Chinese, Korean, German, French, Spanish, Portuguese, Russian, Italian
static const wchar_t *const WORDS[][NAMES] = {
    {L"toggle switch", L"search box", L"heading", L"dialog", L"alert dialog", L"alert", L"status", L"tab panel", L"radio group"},
    {L"トグル スイッチ", L"検索ボックス", L"見出し", L"ダイアログ", L"警告ダイアログ", L"警告", L"状態", L"タブ パネル", L"ラジオ グループ"},
    {L"切换开关", L"搜索框", L"标题", L"对话框", L"警告对话框", L"警告", L"状态", L"选项卡面板", L"单选按钮组"},
    {L"切換開關", L"搜尋方塊", L"標題", L"對話方塊", L"警示對話方塊", L"警示", L"狀態", L"索引標籤面板", L"選項按鈕群組"},
    {L"토글 스위치", L"검색 상자", L"제목", L"대화 상자", L"경고 대화 상자", L"경고", L"상태", L"탭 패널", L"라디오 그룹"},
    {L"Umschalter", L"Suchfeld", L"Überschrift", L"Dialogfeld", L"Warnungsdialogfeld", L"Warnung", L"Status", L"Registerkartenbereich", L"Optionsfeldgruppe"},
    {L"bouton bascule", L"zone de recherche", L"titre", L"boîte de dialogue", L"boîte de dialogue d’alerte", L"alerte", L"état", L"panneau d’onglet", L"groupe de cases d’option"},
    {L"conmutador", L"cuadro de búsqueda", L"título", L"cuadro de diálogo", L"cuadro de diálogo de alerta", L"alerta", L"estado", L"panel de pestaña", L"grupo de botones de opción"},
    {L"botão de alternância", L"caixa de pesquisa", L"título", L"caixa de diálogo", L"caixa de diálogo de alerta", L"alerta", L"status", L"painel da guia", L"grupo de botões de opção"},
    {L"переключатель", L"поле поиска", L"заголовок", L"диалоговое окно", L"диалоговое окно с предупреждением", L"предупреждение", L"состояние", L"панель вкладки", L"группа переключателей"},
    {L"interruttore", L"casella di ricerca", L"intestazione", L"finestra di dialogo", L"finestra di dialogo di avviso", L"avviso", L"stato", L"pannello della scheda", L"gruppo di pulsanti di opzione"},
};

const wchar_t *calledFor(uint32_t role) {
    int which;
    switch (role) {
        case R_SWITCH: which = SWITCH; break;
        case R_SEARCH: which = SEARCH_BOX; break;
        case R_HEADING: which = HEADING; break;
        case R_DIALOG: which = DIALOG_; break;
        case R_ALERT_DIALOG: which = ALERT_DIALOG_; break;
        case R_ALERT: which = ALERT_; break;
        case R_STATUS: which = STATUS_; break;
        case R_TAB_PANEL: which = TAB_PANEL_; break;
        case R_RADIO_GROUP: which = RADIO_GROUP_; break;
        default: return L"";
    }
    const uint32_t l = speaks();
    return WORDS[l < std::size(WORDS) ? l : 0][which];
}
}
