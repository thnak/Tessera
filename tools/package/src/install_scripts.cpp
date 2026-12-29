// SPDX-License-Identifier: MIT

#include "install_scripts.hpp"

namespace tessera::packaging {
namespace {

// The id and name are validated by the app identity, and data paths by is_safe_relative_path, so
// none of them can hold a quote.
std::string variables(const Payload& payload) {
    std::string text = "id='" + payload.identity.id + "'\n";
    text += "name='" + payload.identity.name + "'\n";
    return text;
}

std::string data_of(const Payload& payload, DataKind kind) {
    std::string lines;
    for (const DataEntry& entry : payload.config.data) {
        if (entry.kind == kind) {
            lines += "    \"$1\" " + std::string(to_string(kind)) + " \"$2/" + entry.path + "\"\n";
        }
    }
    return lines.empty() ? "    :\n" : lines;
}

constexpr std::string_view kInstallBody = R"SH(
usage() {
    echo "usage: $0 [--system]"
    echo "  Installs for the current user (~/.local). --system installs for every user (root)."
}

system=0
for argument in "$@"; do
    case "$argument" in
        --system) system=1 ;;
        -h | --help) usage; exit 0 ;;
        *) echo "$name: unknown option $argument" >&2; usage >&2; exit 2 ;;
    esac
done
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)

if [ "$system" = 1 ]; then
    if [ "$per_machine" != 1 ]; then
        echo "$name: this app does not declare a per-machine install (package.perMachine)" >&2
        exit 2
    fi
    prefix="${TESSERA_SYSTEM_PREFIX:-}"
    if [ -z "$prefix" ] && [ "$(id -u)" != 0 ]; then
        echo "$name: --system needs root" >&2
        exit 1
    fi
    root="$prefix/opt/$id"
    bin_dir="$prefix/usr/local/bin"
    data_dir="$prefix/usr/local/share"
else
    : "${HOME:?HOME is not set}"
    root="$HOME/.local/opt/$id"
    bin_dir="$HOME/.local/bin"
    data_dir="${XDG_DATA_HOME:-$HOME/.local/share}"
fi

if [ -e "$root" ] && [ ! -f "$root/.tessera-install" ]; then
    echo "$name: $root exists and was not made by this installer; not touching it" >&2
    exit 1
fi
mkdir -p "$root"
if [ "$system" = 1 ]; then
    echo system > "$root/.tessera-install"
else
    echo user > "$root/.tessera-install"
fi
# A reinstall replaces the program files; user data lives elsewhere.
rm -rf -- "$root/slots" "$root/state.json" "$root/state.lock" "$root/stage.lock"
rm -f -- "$root"/state.json.*.tmp "$root"/current.*.tmp
cp -R "$here/root/." "$root/"
cp "$here/uninstall.sh" "$root/uninstall.sh"
chmod 755 "$root/$name" "$root/slots/a/$name" "$root/uninstall.sh"
record="$root/installed-files"
: > "$record"

share="$root/slots/a/share"
(cd "$share" && find . -type f) | while IFS= read -r file; do
    file=${file#./}
    target="$data_dir/$file"
    mkdir -p "$(dirname -- "$target")"
    case "$file" in
        applications/*.desktop)
            # The desktop entry specification quotes an Exec path that may hold spaces.
            escaped=$(printf '%s' "$root/$name" | sed 's/[\\"`$]/\\&/g; s/%/%%/g')
            while IFS= read -r line; do
                case "$line" in
                    Exec=*) printf 'Exec="%s"%s\n' "$escaped" "${line#Exec=$name}" ;;
                    *) printf '%s\n' "$line" ;;
                esac
            done < "$share/$file" > "$target"
            ;;
        *) cp "$share/$file" "$target" ;;
    esac
    printf '%s\n' "$target" >> "$record"
done

mkdir -p "$bin_dir"
link="$bin_dir/$name"
if [ ! -e "$link" ] && [ ! -L "$link" ] || [ "$(readlink "$link" 2>/dev/null)" = "$root/$name" ]; then
    ln -sfn "$root/$name" "$link"
    printf '%s\n' "$link" >> "$record"
else
    echo "$name: $link exists; not replacing it" >&2
fi
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$data_dir/applications" >/dev/null 2>&1 || true
fi
if [ -d "$data_dir/mime/packages" ] && command -v update-mime-database >/dev/null 2>&1; then
    update-mime-database "$data_dir/mime" >/dev/null 2>&1 || true
fi
echo "$name installed in $root"
echo "Uninstall with: $root/uninstall.sh"
)SH";

constexpr std::string_view kUninstallBody = R"SH(
usage() {
    echo "usage: $0 [--purge | --keep-data]"
    echo "  Caches are always removed. Settings and documents are kept unless --purge is given"
    echo "  or confirmed at the prompt."
}

mode=ask
for argument in "$@"; do
    case "$argument" in
        --purge) mode=purge ;;
        --keep-data) mode=keep ;;
        -h | --help) usage; exit 0 ;;
        *) echo "$name: unknown option $argument" >&2; usage >&2; exit 2 ;;
    esac
done
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if [ ! -f "$root/.tessera-install" ]; then
    echo "$name: $root is not an installed copy; run the uninstall.sh of the install" >&2
    exit 1
fi

remove() {
    if [ -e "$2" ] || [ -L "$2" ]; then
        rm -rf -- "$2"
        echo "removed $1: $2"
    fi
}
keep() {
    if [ -e "$2" ]; then
        echo "kept $1: $2"
    fi
}
show() {
    if [ -e "$2" ]; then
        echo "  $1: $2"
    fi
}

if [ "$(cat "$root/.tessera-install")" = user ]; then
    cache_base="${XDG_CACHE_HOME:-$HOME/.cache}"
    config_base="${XDG_CONFIG_HOME:-$HOME/.config}"
    data_base="${XDG_DATA_HOME:-$HOME/.local/share}"
    caches remove "$cache_base"
    if [ "$mode" = ask ]; then
        mode=keep
        if [ -t 0 ]; then
            echo "Your data:"
            settings_of show "$config_base"
            documents_of show "$data_base"
            printf 'Also remove your settings and documents listed above? [y/N] '
            read -r answer || answer=
            case "$answer" in y | Y | yes) mode=purge ;; esac
        fi
    fi
    if [ "$mode" = purge ]; then
        settings_of remove "$config_base"
        documents_of remove "$data_base"
    else
        settings_of keep "$config_base"
        documents_of keep "$data_base"
    fi
else
    echo "per-machine uninstall: each user's data is left in place"
fi

if [ -f "$root/installed-files" ]; then
    while IFS= read -r file; do
        rm -f -- "$file"
    done < "$root/installed-files"
fi
# Drop the entries from the shared desktop and MIME caches.
if [ "$(cat "$root/.tessera-install")" = user ]; then
    shared="${XDG_DATA_HOME:-$HOME/.local/share}"
else
    shared="${TESSERA_SYSTEM_PREFIX:-}/usr/local/share"
fi
if command -v update-desktop-database >/dev/null 2>&1 && [ -d "$shared/applications" ]; then
    update-desktop-database "$shared/applications" >/dev/null 2>&1 || true
fi
if command -v update-mime-database >/dev/null 2>&1 && [ -d "$shared/mime/packages" ]; then
    update-mime-database "$shared/mime" >/dev/null 2>&1 || true
fi
rm -rf -- "$root/slots"
rm -f -- "$root/$name" "$root/current" "$root/state.json" "$root/state.lock" \
    "$root/stage.lock" "$root/installed-files" "$root/.tessera-install" "$root/uninstall.sh"
rm -f -- "$root"/state.json.*.tmp "$root"/current.*.tmp
rmdir "$root" 2>/dev/null || echo "$name: $root holds other files; left in place"
echo "$name uninstalled"
)SH";

} // namespace

std::string install_script(const Payload& payload) {
    std::string text =
        "#!/bin/sh\n# Generated by `tessera package`.\nset -eu\n" + variables(payload);
    text += std::string("per_machine=") + (payload.config.per_machine ? "1" : "0") + "\n";
    text += kInstallBody;
    return text;
}

std::string uninstall_script(const Payload& payload) {
    std::string text =
        "#!/bin/sh\n# Generated by `tessera package`.\nset -eu\n" + variables(payload);
    // $1 is the action (remove, keep or show), $2 the base directory of the kind.
    text += "caches() {\n" + data_of(payload, DataKind::Cache) + "}\n";
    text += "settings_of() {\n" + data_of(payload, DataKind::Settings) + "}\n";
    text += "documents_of() {\n" + data_of(payload, DataKind::Documents) + "}\n";
    text += kUninstallBody;
    return text;
}

} // namespace tessera::packaging
