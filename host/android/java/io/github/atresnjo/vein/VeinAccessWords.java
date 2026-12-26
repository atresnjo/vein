package io.github.atresnjo.vein;

import java.util.Locale;

/**
 * The words TalkBack hears for what Android has no state or role of its own for: a mixed checkbox, data that is not
 * accepted, the current one of several, a link, moving a row, the stepper's buttons, the parts of the player, the map
 * and the photo picker. In the language the app writes in (A4's `VeinSystemState.written`), with the same words as
 * host/shared/words.blood where it has them; English otherwise.
 */
final class VeinAccessWords {
    private VeinAccessWords() {}

    static final int MIXED = 0, INVALID = 1, CURRENT = 2, CURRENT_PAGE = 3, CURRENT_STEP = 4, CURRENT_PLACE = 5, CURRENT_DATE = 6,
        CURRENT_TIME = 7, MOVE_UP = 8, MOVE_DOWN = 9, MOVE_LEFT = 10, MOVE_RIGHT = 11, LINK = 12,
        CLOSE = 13, BACK = 14, FORWARD = 15, ADD = 16, DELETE = 17, SEARCH = 18, SETTINGS = 19, MORE = 20, SHARE = 21, EDIT = 22,
        MENU = 23, DONE = 24, INFO = 25, FAVORITE = 26, PLAY = 27, PAUSE = 28, REFRESH = 29, SEND = 30, HELP = 31,
        DECREMENT = 32, INCREMENT = 33, MARKER = 34, PICK_PHOTOS = 35, PICKED_PHOTO = 36, UNPICK = 37, POSITION = 38,
        PICTURE_IN_PICTURE = 39, FULL_SCREEN = 40, LEAVE_FULL_SCREEN = 41, SHOW_CONTROLS = 42;

    private static final String[] LANGUAGES = {"en", "ja", "zh", "zh-Hant", "ko", "de", "fr", "es", "pt", "ru", "it"};
    private static final String[][] WORDS = {
        {"mixed", "invalid data", "current", "current page", "current step", "current location", "current date", "current time",
            "Move up", "Move down", "Move left", "Move right", "link",
            "Close", "Back", "Forward", "Add", "Delete", "Search", "Settings", "More", "Share", "Edit", "Menu", "Done", "Info", "Favorite", "Play", "Pause", "Refresh", "Send", "Help",
            "Decrement", "Increment", "Marker", "Pick photos", "Picked photo", "unpick", "Position", "Picture in picture", "Full screen", "Leave full screen", "Show controls"},
        {"一部選択", "無効なデータ", "現在", "現在のページ", "現在のステップ", "現在の場所", "現在の日付", "現在の時刻",
            "上に移動", "下に移動", "左に移動", "右に移動", "リンク",
            "閉じる", "戻る", "進む", "追加", "削除", "検索", "設定", "その他", "共有", "編集", "メニュー", "完了", "情報", "お気に入り", "再生", "一時停止", "更新", "送信", "ヘルプ",
            "減らす", "増やす", "マーカー", "写真を選択", "選択した写真", "選択を解除", "再生位置", "ピクチャ・イン・ピクチャ", "フルスクリーン", "フルスクリーンを終了", "コントロールを表示"},
        {"部分选中", "数据无效", "当前", "当前页面", "当前步骤", "当前位置", "当前日期", "当前时间",
            "上移", "下移", "左移", "右移", "链接",
            "关闭", "返回", "前进", "添加", "删除", "搜索", "设置", "更多", "共享", "编辑", "菜单", "完成", "信息", "收藏", "播放", "暂停", "刷新", "发送", "帮助",
            "减少", "增加", "标记", "选择照片", "已选照片", "取消选择", "播放位置", "画中画", "全屏", "退出全屏", "显示控件"},
        {"部分選取", "資料無效", "目前", "目前頁面", "目前步驟", "目前位置", "目前日期", "目前時間",
            "上移", "下移", "左移", "右移", "連結",
            "關閉", "返回", "前進", "新增", "刪除", "搜尋", "設定", "更多", "分享", "編輯", "選單", "完成", "資訊", "收藏", "播放", "暫停", "重新整理", "傳送", "輔助說明",
            "減少", "增加", "標記", "選擇照片", "已選照片", "取消選擇", "播放位置", "子母畫面", "全螢幕", "結束全螢幕", "顯示控制項"},
        {"일부 선택됨", "잘못된 데이터", "현재", "현재 페이지", "현재 단계", "현재 위치", "현재 날짜", "현재 시간",
            "위로 이동", "아래로 이동", "왼쪽으로 이동", "오른쪽으로 이동", "링크",
            "닫기", "뒤로", "앞으로", "추가", "삭제", "검색", "설정", "더 보기", "공유", "편집", "메뉴", "완료", "정보", "즐겨찾기", "재생", "일시정지", "새로고침", "보내기", "도움말",
            "감소", "증가", "마커", "사진 선택", "선택한 사진", "선택 해제", "재생 위치", "PIP 모드", "전체 화면", "전체 화면 종료", "컨트롤 표시"},
        {"gemischt", "ungültige Daten", "aktuell", "aktuelle Seite", "aktueller Schritt", "aktueller Ort", "aktuelles Datum", "aktuelle Uhrzeit",
            "Nach oben", "Nach unten", "Nach links", "Nach rechts", "Link",
            "Schließen", "Zurück", "Weiter", "Hinzufügen", "Löschen", "Suchen", "Einstellungen", "Mehr", "Teilen", "Bearbeiten", "Menü", "Fertig", "Info", "Favorit", "Wiedergabe", "Pause", "Aktualisieren", "Senden", "Hilfe",
            "Verringern", "Erhöhen", "Markierung", "Fotos auswählen", "Ausgewähltes Foto", "Auswahl aufheben", "Position", "Bild im Bild", "Vollbild", "Vollbild beenden", "Steuerelemente einblenden"},
        {"mixte", "données non valides", "actuel", "page actuelle", "étape actuelle", "emplacement actuel", "date actuelle", "heure actuelle",
            "Monter", "Descendre", "Déplacer vers la gauche", "Déplacer vers la droite", "lien",
            "Fermer", "Retour", "Suivant", "Ajouter", "Supprimer", "Rechercher", "Réglages", "Plus", "Partager", "Modifier", "Menu", "Terminé", "Infos", "Favori", "Lire", "Pause", "Actualiser", "Envoyer", "Aide",
            "Diminuer", "Augmenter", "Repère", "Choisir des photos", "Photo choisie", "désélectionner", "Position", "Image dans l’image", "Plein écran", "Quitter le plein écran", "Afficher les commandes"},
        {"mixto", "datos no válidos", "actual", "página actual", "paso actual", "ubicación actual", "fecha actual", "hora actual",
            "Mover arriba", "Mover abajo", "Mover a la izquierda", "Mover a la derecha", "enlace",
            "Cerrar", "Atrás", "Adelante", "Añadir", "Eliminar", "Buscar", "Ajustes", "Más", "Compartir", "Editar", "Menú", "Listo", "Información", "Favorito", "Reproducir", "Pausa", "Actualizar", "Enviar", "Ayuda",
            "Disminuir", "Aumentar", "Marcador", "Elegir fotos", "Foto elegida", "anular la selección", "Posición", "Imagen en imagen", "Pantalla completa", "Salir de pantalla completa", "Mostrar controles"},
        {"misto", "dados inválidos", "atual", "página atual", "passo atual", "local atual", "data atual", "hora atual",
            "Mover para cima", "Mover para baixo", "Mover para a esquerda", "Mover para a direita", "link",
            "Fechar", "Voltar", "Avançar", "Adicionar", "Excluir", "Pesquisar", "Configurações", "Mais", "Compartilhar", "Editar", "Menu", "Concluído", "Informações", "Favorito", "Reproduzir", "Pausar", "Atualizar", "Enviar", "Ajuda",
            "Diminuir", "Aumentar", "Marcador", "Escolher fotos", "Foto escolhida", "desmarcar", "Posição", "Picture-in-picture", "Tela cheia", "Sair da tela cheia", "Mostrar controles"},
        {"частично", "недопустимые данные", "текущий", "текущая страница", "текущий шаг", "текущее местоположение", "текущая дата", "текущее время",
            "Переместить вверх", "Переместить вниз", "Переместить влево", "Переместить вправо", "ссылка",
            "Закрыть", "Назад", "Вперёд", "Добавить", "Удалить", "Поиск", "Настройки", "Ещё", "Поделиться", "Изменить", "Меню", "Готово", "Информация", "Избранное", "Воспроизвести", "Пауза", "Обновить", "Отправить", "Справка",
            "Уменьшить", "Увеличить", "Метка", "Выбрать фото", "Выбранное фото", "отменить выбор", "Позиция", "Картинка в картинке", "Полноэкранный режим", "Выйти из полноэкранного режима", "Показать элементы управления"},
        {"misto", "dati non validi", "attuale", "pagina attuale", "passaggio attuale", "posizione attuale", "data attuale", "ora attuale",
            "Sposta su", "Sposta giù", "Sposta a sinistra", "Sposta a destra", "link",
            "Chiudi", "Indietro", "Avanti", "Aggiungi", "Elimina", "Cerca", "Impostazioni", "Altro", "Condividi", "Modifica", "Menu", "Fine", "Info", "Preferito", "Riproduci", "Pausa", "Aggiorna", "Invia", "Aiuto",
            "Diminuisci", "Aumenta", "Indicatore", "Scegli foto", "Foto scelta", "deseleziona", "Posizione", "Picture in picture", "Schermo intero", "Esci da schermo intero", "Mostra controlli"},
    };

    static String word(int n) {
        String[] all = WORDS[language()];
        return n >= 0 && n < all.length ? all[n] : "";
    }

    /** The symbols whose meaning is plain, by the names of SF Symbols, and what they are called. */
    private static final String[] SYMBOLS = {
        "xmark", "x.circle", "multiply", "chevron.left", "chevron.backward", "arrow.left", "arrow.backward", "chevron.right",
        "chevron.forward", "arrow.right", "arrow.forward", "plus", "trash", "delete.left", "magnifyingglass", "gear", "gearshape",
        "slider.horizontal.3", "ellipsis", "square.and.arrow.up", "pencil", "square.and.pencil", "line.3.horizontal",
        "line.horizontal.3", "list.bullet", "checkmark", "info", "heart", "star", "bookmark", "play", "pause", "arrow.clockwise",
        "arrow.triangle.2.circlepath", "paperplane", "arrow.up", "questionmark",
    };
    private static final int[] MEANS = {
        CLOSE, CLOSE, CLOSE, BACK, BACK, BACK, BACK, FORWARD, FORWARD, FORWARD, FORWARD, ADD, DELETE, DELETE, SEARCH, SETTINGS, SETTINGS,
        SETTINGS, MORE, SHARE, EDIT, EDIT, MENU, MENU, MENU, DONE, INFO, FAVORITE, FAVORITE, FAVORITE, PLAY, PAUSE, REFRESH, REFRESH, SEND,
        SEND, HELP,
    };
    /**
     * What a button that shows only the symbol `name` is called when the app gave it no label: the word for what the
     * symbol plainly means (`xmark.circle.fill` is "Close"), or else its name in words ("bell badge").
     */
    static String symbol(String name) {
        if (name == null || name.isEmpty()) return "";
        for (String n = name; !n.isEmpty(); ) {
            for (int i = 0; i < SYMBOLS.length; i++) if (SYMBOLS[i].equals(n)) return word(MEANS[i]);
            int dot = n.lastIndexOf('.');
            if (dot < 0) break;
            n = n.substring(0, dot);
        }
        StringBuilder b = new StringBuilder();
        for (String part : name.split("\\.")) {
            if (part.equals("fill") || part.equals("circle") || part.equals("square") || part.equals("rectangle") || part.matches("\\d+")) continue;
            if (b.length() > 0) b.append(' ');
            b.append(part);
        }
        return b.toString();
    }

    /** The place in `LANGUAGES` of the language the app writes in; 0, English, for one Vein has no words in. */
    private static int language() {
        Locale l;
        try { l = VeinSystemState.written(); } catch (RuntimeException e) { l = Locale.getDefault(); }
        String lang = l.getLanguage(), script = l.getScript(), region = l.getCountry();
        if (lang.equals("zh") && (script.equals("Hant") || region.equals("TW") || region.equals("HK") || region.equals("MO"))) return 3;
        for (int i = 0; i < LANGUAGES.length; i++) if (LANGUAGES[i].equals(lang)) return i;
        return 0;
    }
}
