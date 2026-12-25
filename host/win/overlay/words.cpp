#include "words.h"
#pragma comment(lib, "user32.lib")

namespace vein::words {

// A row for each word, in the order of `Own`; a column for each language, in the order of `speaks()`. Null is as in English.
static const char *const ALL[COUNT][11] = {
    {"Ctrl", nullptr, nullptr, nullptr, nullptr, "Strg"},
    {"Shift", nullptr, nullptr, nullptr, nullptr, "Umschalt", "Maj", "Mayús", nullptr, nullptr, "Maiusc"},
    {"Enter", nullptr, nullptr, nullptr, nullptr, "Eingabe", "Entrée", "Entrar", nullptr, nullptr, "Invio"},
    {"Esc", nullptr, nullptr, nullptr, nullptr, nullptr, "Échap"},
    {"Backspace", nullptr, nullptr, nullptr, nullptr, "Rück", "Retour arr.", "Retroceso"},
    {"Del", nullptr, nullptr, nullptr, nullptr, "Entf", "Suppr", "Supr", nullptr, nullptr, "Canc"},
    {"Home", nullptr, nullptr, nullptr, nullptr, "Pos1", "Origine", "Inicio"},
    {"End", nullptr, nullptr, nullptr, nullptr, "Ende", "Fin", "Fin", nullptr, nullptr, "Fine"},
    {"PgUp", nullptr, nullptr, nullptr, nullptr, "Bild auf", "Pg préc.", "Re Pág", nullptr, nullptr, "PgSu"},
    {"PgDn", nullptr, nullptr, nullptr, nullptr, "Bild ab", "Pg suiv.", "Av Pág", nullptr, nullptr, "PgGiù"},
    {"Space", "スペース", "空格键", "空白鍵", "스페이스바", "Leertaste", "Espace", "Espacio", "Espaço", "Пробел", "Spazio"},
    {"Ins", nullptr, nullptr, nullptr, nullptr, "Einfg", "Inser"},
    {"File", "ファイル", "文件", "檔案", "파일", "Datei", "Fichier", "Archivo", "Arquivo", "Файл"},
    {"Edit", "編集", "编辑", "編輯", "편집", "Bearbeiten", "Édition", "Edición", "Editar", "Правка", "Modifica"},
    {"Window", "ウィンドウ", "窗口", "視窗", "창", "Fenster", "Fenêtre", "Ventana", "Janela", "Окно", "Finestra"},
    {"Help", "ヘルプ", "帮助", "說明", "도움말", "Hilfe", "Aide", "Ayuda", "Ajuda", "Справка", "Guida"},
    {"Settings", "設定", "设置", "設定", "설정", "Einstellungen", "Paramètres", "Configuración", "Configurações", "Параметры", "Impostazioni"},
    {"About", "バージョン情報", "关于", "關於", "정보", "Info", "À propos", "Acerca de", "Sobre", "О программе", "Informazioni"},
    {"Exit", "終了", "退出", "結束", "끝내기", "Beenden", "Quitter", "Salir", "Sair", "Выход", "Esci"},
    {"Undo", "元に戻す", "撤消", "復原", "실행 취소", "Rückgängig", "Annuler", "Deshacer", "Desfazer", "Отменить", "Annulla"},
    {"Redo", "やり直し", "恢复", "取消復原", "다시 실행", "Wiederholen", "Rétablir", "Rehacer", "Refazer", "Повторить", "Ripeti"},
    {"Cut", "切り取り", "剪切", "剪下", "잘라내기", "Ausschneiden", "Couper", "Cortar", "Recortar", "Вырезать", "Taglia"},
    {"Copy", "コピー", "复制", "複製", "복사", "Kopieren", "Copier", "Copiar", "Copiar", "Копировать", "Copia"},
    {"Paste", "貼り付け", "粘贴", "貼上", "붙여넣기", "Einfügen", "Coller", "Pegar", "Colar", "Вставить", "Incolla"},
    {"Paste as plain text", "テキストのみ貼り付け", "粘贴为纯文本", "貼上為純文字", "텍스트만 붙여넣기", "Als Nur-Text einfügen", "Coller en texte brut", "Pegar como texto sin formato", "Colar como texto sem formatação", "Вставить как обычный текст", "Incolla come testo normale"},
    {"Delete", "削除", "删除", "刪除", "삭제", "Löschen", "Supprimer", "Eliminar", "Excluir", "Удалить", "Elimina"},
    {"Select all", "すべて選択", "全选", "全選", "모두 선택", "Alles auswählen", "Sélectionner tout", "Seleccionar todo", "Selecionar tudo", "Выделить все", "Seleziona tutto"},
    {"Minimize", "最小化", "最小化", "最小化", "최소화", "Minimieren", "Réduire", "Minimizar", "Minimizar", "Свернуть", "Riduci a icona"},
    {"Maximize", "最大化", "最大化", "最大化", "최대화", "Maximieren", "Agrandir", "Maximizar", "Maximizar", "Развернуть", "Ingrandisci"},
    {"Full screen", "全画面表示", "全屏", "全螢幕", "전체 화면", "Vollbild", "Plein écran", "Pantalla completa", "Tela inteira", "Полноэкранный режим", "Schermo intero"},
    {"Close", "閉じる", "关闭", "關閉", "닫기", "Schließen", "Fermer", "Cerrar", "Fechar", "Закрыть", "Chiudi"},
    {"Recent files", "最近使ったファイル", "最近使用的文件", "最近使用的檔案", "최근 파일", "Zuletzt verwendet", "Fichiers récents", "Archivos recientes", "Arquivos recentes", "Последние файлы", "File recenti"},
    {"Show in Explorer", "エクスプローラーで表示", "在资源管理器中显示", "在檔案總管中顯示", "파일 탐색기에서 보기", "Im Explorer anzeigen", "Afficher dans l’Explorateur", "Mostrar en el Explorador", "Mostrar no Explorador", "Показать в проводнике", "Mostra in Esplora file"},
    {"Search", "検索", "搜索", "搜尋", "검색", "Suchen", "Rechercher", "Buscar", "Pesquisar", "Поиск", "Cerca"},
    {"Clear", "クリア", "清除", "清除", "지우기", "Löschen", "Effacer", "Borrar", "Limpar", "Очистить", "Cancella"},
    {"More", "その他", "更多", "更多", "자세히", "Mehr", "Plus", "Más", "Mais", "Ещё", "Altro"},
    {"Back", "戻る", "返回", "上一頁", "뒤로", "Zurück", "Retour", "Atrás", "Voltar", "Назад", "Indietro"},
    {"Sidebar", "サイドバー", "边栏", "側邊欄", "사이드바", "Seitenleiste", "Barre latérale", "Barra lateral", "Barra lateral", "Боковая панель", "Barra laterale"},
    {"Increase", "増やす", "增加", "增加", "늘리기", "Erhöhen", "Augmenter", "Aumentar", "Aumentar", "Увеличить", "Aumenta"},
    {"Decrease", "減らす", "减少", "減少", "줄이기", "Verringern", "Diminuer", "Disminuir", "Diminuir", "Уменьшить", "Riduci"},
    {"Previous", "前へ", "上一个", "上一個", "이전", "Zurück", "Précédent", "Anterior", "Anterior", "Предыдущий", "Precedente"},
    {"Next", "次へ", "下一个", "下一個", "다음", "Weiter", "Suivant", "Siguiente", "Próximo", "Следующий", "Successivo"},
    {"Refresh", "更新", "刷新", "重新整理", "새로 고침", "Aktualisieren", "Actualiser", "Actualizar", "Atualizar", "Обновить", "Aggiorna"},
    {"Remove", "削除", "移除", "移除", "제거", "Entfernen", "Supprimer", "Quitar", "Remover", "Удалить", "Rimuovi"},
    {"Share", "共有", "共享", "分享", "공유", "Teilen", "Partager", "Compartir", "Compartilhar", "Поделиться", "Condividi"},
    {"Page", "ページ", "页", "頁面", "페이지", "Seite", nullptr, "Página", "Página", "Страница", "Pagina"},
};

const char *own(Own w) {
    if (w >= COUNT) return "";
    const uint32_t l = speaks();
    const char *s = l < 11 ? ALL[w][l] : nullptr;
    return s ? s : ALL[w][0];
}
bool isOwn(Own w, std::string_view s) {
    if (w >= COUNT) return false;
    for (const char *one : ALL[w]) if (one && s == one) return true;
    return false;
}

std::string keys(std::string_view chord) {
    if (chord.empty()) return {};
    uint32_t held = 0;
    for (size_t plus; (plus = chord.find('+')) != chord.npos && plus > 0;) {
        std::string one(chord.substr(0, plus));
        for (char &c : one) if (c >= 'A' && c <= 'Z') c += 32;
        // As the core reads them: Command and Control are both Ctrl, and Ctrl and Alt where an app uses the two.
        if (one == "cmd" || one == "ctrl") held |= held & M_CTRL ? M_CTRL | M_ALT : M_CTRL;
        else if (one == "alt" || one == "option") held |= M_ALT;
        else if (one == "shift") held |= M_SHIFT;
        else if (one == "win") held |= M_WIN;
        else break;
        chord.remove_prefix(plus + 1);
    }
    std::string key(chord);
    if (key.empty()) return {};
    static const std::pair<const char *, Own> NAMED[] = {
        {"return", KeyEnter}, {"esc", KeyEsc}, {"delete", KeyBack}, {"forward", KeyDel}, {"home", KeyHome}, {"end", KeyEnd}, {"pageup", KeyPageUp}, {"pagedown", KeyPageDown}, {"space", KeySpace},
    };
    static const std::pair<const char *, const char *> DRAWN[] = {{"up", "↑"}, {"down", "↓"}, {"left", "←"}, {"right", "→"}, {"tab", "Tab"}};
    std::string shown;
    for (auto &[name, word] : NAMED) if (key == name) shown = own(word);
    for (auto &[name, sign] : DRAWN) if (key == name) shown = sign;
    if (shown.empty()) {
        std::wstring w = wide(key);
        // A function key's name as well as a letter.
        if (!w.empty()) CharUpperBuffW(w.data(), DWORD(w.size()));
        shown = narrow(w);
    }
    std::string s;
    if (held & M_WIN) s += "Win+";
    if (held & M_CTRL) s += std::string(own(KeyCtrl)) + "+";
    if (held & M_ALT) s += "Alt+";
    if (held & M_SHIFT) s += std::string(own(KeyShift)) + "+";
    return s + shown;
}

}
