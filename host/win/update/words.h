// What the installer and the uninstaller say, in the order of `speaks`. %s is the app's name, or its folder.
#pragma once
#include <windows.h>
#include <string>
#include <string_view>

namespace vein::setup {

using Said = const wchar_t *const[11];
inline Said INSTALL_IT = {L"Install %s?", L"%sをインストールしますか？", L"要安装%s吗？", L"要安裝%s嗎？", L"%s을(를) 설치할까요?", L"%s installieren?", L"Installer %s ?", L"¿Instalar %s?", L"Instalar %s?", L"Установить %s?", L"Installare %s?"};
inline Said FOR_YOU = {L"For you only, which needs no administrator, in\n%s", L"あなただけが使えます。管理者の許可は不要です。場所：\n%s", L"仅供你使用，无需管理员权限，位置：\n%s", L"僅供你使用，不需要系統管理員權限，位置：\n%s", L"나만 사용하며 관리자 권한이 필요 없습니다. 위치:\n%s", L"Nur für dich, ohne Administrator, in\n%s", L"Pour vous uniquement, sans administrateur, dans\n%s", L"Solo para ti, sin administrador, en\n%s", L"Só para você, sem administrador, em\n%s", L"Только для вас, без прав администратора, в папке\n%s", L"Solo per te, senza amministratore, in\n%s"};
inline Said INSTALL = {L"Install", L"インストール", L"安装", L"安裝", L"설치", L"Installieren", L"Installer", L"Instalar", L"Instalar", L"Установить", L"Installa"};
inline Said INSTALLING = {L"Installing %s…", L"%sをインストール中…", L"正在安装%s…", L"正在安裝%s…", L"%s 설치 중…", L"%s wird installiert …", L"Installation de %s…", L"Instalando %s…", L"Instalando %s…", L"Установка %s…", L"Installazione di %s…"};
inline Said NOT_INSTALLED = {L"%s could not be installed.", L"%sをインストールできませんでした。", L"无法安装%s。", L"無法安裝%s。", L"%s을(를) 설치할 수 없습니다.", L"%s konnte nicht installiert werden.", L"Impossible d’installer %s.", L"No se ha podido instalar %s.", L"Não foi possível instalar %s.", L"Не удалось установить %s.", L"Impossibile installare %s."};
inline Said RUNS = {L"%s is running. Close it first, then go on.", L"%sは実行中です。終了してから続けてください。", L"%s正在运行。请先关闭它，然后继续。", L"%s正在執行。請先關閉它，然後繼續。", L"%s이(가) 실행 중입니다. 먼저 종료한 다음 계속하세요.", L"%s läuft noch. Beende es zuerst und fahre dann fort.", L"%s est en cours d’exécution. Fermez-la d’abord, puis continuez.", L"%s está abierta. Ciérrala primero y continúa.", L"%s está em execução. Feche-o primeiro e continue.", L"%s сейчас работает. Сначала закройте его, затем продолжите.", L"%s è in esecuzione. Chiudila prima, poi continua."};
inline Said REMOVE_IT = {L"Remove %s?", L"%sを削除しますか？", L"要移除%s吗？", L"要移除%s嗎？", L"%s을(를) 제거할까요?", L"%s entfernen?", L"Supprimer %s ?", L"¿Eliminar %s?", L"Remover %s?", L"Удалить %s?", L"Rimuovere %s?"};
inline Said REMOVE = {L"Remove", L"削除", L"移除", L"移除", L"제거", L"Entfernen", L"Supprimer", L"Eliminar", L"Remover", L"Удалить", L"Rimuovi"};
inline Said DATA_TOO = {L"Also delete everything it saved", L"保存したデータもすべて削除", L"同时删除它保存的所有数据", L"同時刪除它儲存的所有資料", L"저장한 데이터도 모두 삭제", L"Auch alles löschen, was es gesichert hat", L"Supprimer aussi tout ce qu’elle a enregistré", L"Eliminar también todo lo que ha guardado", L"Apagar também tudo o que ele salvou", L"Удалить также все сохранённые данные", L"Elimina anche tutto ciò che ha salvato"};
inline Said NOT_REMOVED = {L"%s could not be removed completely.", L"%sを完全には削除できませんでした。", L"无法完全移除%s。", L"無法完全移除%s。", L"%s을(를) 완전히 제거할 수 없습니다.", L"%s konnte nicht vollständig entfernt werden.", L"Impossible de supprimer entièrement %s.", L"No se ha podido eliminar %s por completo.", L"Não foi possível remover %s por completo.", L"Не удалось полностью удалить %s.", L"Impossibile rimuovere completamente %s."};

inline std::wstring filled(const wchar_t *text, std::wstring_view with) {
    std::wstring s = text;
    if (const size_t at = s.find(L"%s"); at != s.npos) s.replace(at, 2, with);
    return s;
}

}
