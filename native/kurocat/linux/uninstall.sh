#!/usr/bin/env bash
# 卸载通过 install.sh 免密码安装的 KuroCat（只删除当前用户目录下的文件）。
# 如果你是用 .deb 安装的，请改用：sudo apt remove kurocat
set -uo pipefail

# Messages follow the terminal locale: zh_* (or unset) → 中文, ru_* → Русский, anything else → English.
case "${LC_ALL:-${LC_MESSAGES:-${LANG:-}}}" in
    ru*) KC_LANG=ru ;;
    zh*|""|C|POSIX) KC_LANG=zh ;;
    *) KC_LANG=en ;;
esac
msg() { case "$KC_LANG" in en) printf '%s\n' "$2" ;; ru) printf '%s\n' "$3" ;; *) printf '%s\n' "$1" ;; esac; }

DATA_HOME="${XDG_DATA_HOME:-$HOME/.local/share}"
CONFIG_HOME="${XDG_CONFIG_HOME:-$HOME/.config}"

pkill -x kurocat >/dev/null 2>&1 || true
rm -f "$HOME/.local/bin/kurocat" \
      "$DATA_HOME/applications/kurocat.desktop" \
      "$DATA_HOME/icons/hicolor/scalable/apps/kurocat.svg" \
      "$CONFIG_HOME/autostart/kurocat.desktop"
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$DATA_HOME/applications" >/dev/null 2>&1 || true

RULE_DST="/etc/udev/rules.d/99-kurocat-input-uaccess.rules"
if [ -f "$RULE_DST" ]; then
    RULE_REMOVED=0
    RULE_USE_SUDO=0
    if [ "$(id -u)" -eq 0 ] || { [ -w "$RULE_DST" ] && [ -w /etc/udev/rules.d ]; }; then
        rm -f "$RULE_DST" >/dev/null 2>&1 && RULE_REMOVED=1
    elif command -v sudo >/dev/null 2>&1 && sudo -n true >/dev/null 2>&1; then
        RULE_USE_SUDO=1
        sudo -n rm -f "$RULE_DST" >/dev/null 2>&1 && RULE_REMOVED=1
    fi

    if [ "$RULE_REMOVED" = 1 ] && [ ! -f "$RULE_DST" ]; then
        if command -v udevadm >/dev/null 2>&1; then
            if [ "$RULE_USE_SUDO" = 1 ]; then
                sudo -n udevadm control --reload-rules >/dev/null 2>&1 || true
                sudo -n udevadm trigger --subsystem-match=input >/dev/null 2>&1 || true
            else
                udevadm control --reload-rules >/dev/null 2>&1 || true
                udevadm trigger --subsystem-match=input >/dev/null 2>&1 || true
            fi
        fi
        msg "已清理输入权限 udev 规则（${RULE_DST}），重新登录后 ACL 将完全回收。" \
            "Removed input access udev rule (${RULE_DST}). Log out and back in to clear the session ACL." \
            "Правило udev для доступа к вводу удалено (${RULE_DST}). Перелогиньтесь, чтобы сбросить ACL сеанса."
    else
        msg "检测到 ${RULE_DST}，当前权限不足未能自动删除。如需清理，请执行：sudo rm -f ${RULE_DST} && sudo udevadm control --reload-rules && sudo udevadm trigger --subsystem-match=input" \
            "Found ${RULE_DST}, but could not remove it without elevated privileges. To remove it manually, run: sudo rm -f ${RULE_DST} && sudo udevadm control --reload-rules && sudo udevadm trigger --subsystem-match=input" \
            "Обнаружен файл ${RULE_DST}, но прав для удаления недостаточно. Чтобы удалить вручную, выполните: sudo rm -f ${RULE_DST} && sudo udevadm control --reload-rules && sudo udevadm trigger --subsystem-match=input"
    fi
fi

msg "KuroCat 已卸载。（设置文件保留在 $CONFIG_HOME/kurocat，如不需要可手动删除）" \
    "KuroCat is uninstalled. (Settings are kept in $CONFIG_HOME/kurocat; delete that folder if you don't need them.)" \
    "KuroCat удалён. (Настройки остались в $CONFIG_HOME/kurocat — удалите эту папку, если они не нужны.)"
