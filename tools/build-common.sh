# Shared by the plugins' build.sh files; source it after parsing the options.
# shellcheck shell=bash
#
# When fooyin is installed as a Flatpak, plugins are built for it by default.
# --prefix and --install ask for a fooyin installed on the system instead.

flatpak_installed() {
    command -v flatpak >/dev/null && flatpak info org.fooyin.fooyin >/dev/null 2>&1
}

# True when this run should build for the Flatpak.
targets_flatpak() {
    [[ "${DO_INSTALL_FLATPAK}" == true ]] && return 0
    [[ -z "${FOOYIN_PREFIX}" && "${DO_INSTALL}" == false ]] && flatpak_installed
}

# build_for_flatpak PLUGIN: builds it and, with --install-flatpak, installs it.
build_for_flatpak() {
    local options=()
    [[ "${DO_INSTALL_FLATPAK}" == true ]] || options+=(--no-install)
    [[ -n "${MARCH}" ]] || options+=(--portable)
    [[ "${BUILD_TYPE}" != Debug || "${DO_COVERAGE}" == true ]] || options+=(--debug)
    [[ "${CLEAN:-false}" == false ]] || options+=(--clean)
    "${REPO_ROOT}/tools/build-flatpak.sh" "${options[@]}" "$1"
}
