"""Install the Campus C3 board and water component into a XiaoZhi source tree."""

import argparse
import shutil
from pathlib import Path


def replace_once(path: Path, old: str, new: str) -> None:
    content = path.read_text(encoding="utf-8")
    if content.count(old) != 1:
        raise ValueError(f"Expected one integration point in {path}: {old[:50]!r}")
    path.write_text(content.replace(old, new, 1), encoding="utf-8")


def apply(source: Path) -> None:
    source = source.resolve()
    firmware = Path(__file__).resolve().parent
    if not (source / "main" / "Kconfig.projbuild").is_file():
        raise ValueError("Expected a XiaoZhi firmware source directory")
    board_target = source / "main" / "boards" / "campus" / "c3-supermini"
    component_target = source / "components" / "water798"
    if board_target.exists() or component_target.exists():
        raise ValueError("Campus overlay is already present; use a clean source tree")

    kconfig = source / "main" / "Kconfig.projbuild"
    cmake = source / "main" / "CMakeLists.txt"
    replace_once(kconfig,
        '    config BOARD_TYPE_ATK_DNESP32S3\n',
        '    config BOARD_TYPE_CAMPUS_C3\n'
        '        bool "Campus ESP32-C3 SuperMini"\n'
        '        depends on IDF_TARGET_ESP32C3\n\n'
        '    config BOARD_TYPE_ATK_DNESP32S3\n')
    replace_once(kconfig,
        '    depends on BOARD_TYPE_BREAD_COMPACT_WIFI || BOARD_TYPE_BREAD_COMPACT_ML307',
        '    depends on BOARD_TYPE_CAMPUS_C3 || BOARD_TYPE_BREAD_COMPACT_WIFI || BOARD_TYPE_BREAD_COMPACT_ML307')
    replace_once(cmake,
        'if(CONFIG_BOARD_TYPE_BREAD_COMPACT_WIFI)\n',
        'if(CONFIG_BOARD_TYPE_CAMPUS_C3)\n'
        '    set(BOARD_DIR "campus/c3-supermini")\n'
        '    set(BUILTIN_TEXT_FONT font_noto_sans_basic_14_1)\n'
        '    set(BUILTIN_ICON_FONT font_material_symbols_14_1)\n'
        'elseif(CONFIG_BOARD_TYPE_BREAD_COMPACT_WIFI)\n')
    replace_once(cmake,
        'set(MAIN_PRIV_REQUIRES_EXTRA "")\n',
        'set(MAIN_PRIV_REQUIRES_EXTRA "")\n'
        'list(APPEND MAIN_PRIV_REQUIRES_EXTRA water798 esp_driver_rmt lwip esp_netif mbedtls esp_hw_support)\n')

    # XiaoZhi applies its display timezone to the system clock. API signatures
    # need a UTC timestamp, so keep the offset used by this exact OTA response.
    ota = source / "main" / "ota.cc"
    replace_once(ota, '#include "ota.h"', '#include "ota.h"\n#include "shower.h"')
    replace_once(ota, '            settimeofday(&tv, NULL);',
        '            if (settimeofday(&tv, NULL) == 0) {\n'
        '                shower::SetClockOffset(cJSON_IsNumber(timezone_offset) ? timezone_offset->valueint : 0);\n'
        '            }')
    shutil.copy2(firmware / "campus4m.csv", source / "partitions" / "v2" / "campus4m.csv")
    board_target.mkdir(parents=True)
    for name in ("campus_c3_board.cc", "config.h", "config.json", "robot_motion.h", "robot_face.h", "lamp.h", "desk_usb.h", "desk_wifi.h"):
        shutil.copy2(firmware / "board" / name, board_target / name)
    shutil.copy2(firmware / "board_pins.h", board_target / "board_pins.h")
    component_target.mkdir(parents=True)
    for name in ("CMakeLists.txt", "water798_client.h", "water798_client.cc", "water798_mcp.h", "shower.h", "shower.cc"):
        shutil.copy2(firmware / name, component_target / name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("xiaozhi_source", type=Path)
    args = parser.parse_args()
    apply(args.xiaozhi_source)
