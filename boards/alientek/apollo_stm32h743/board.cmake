# ALIENTEK Apollo STM32H743 board.cmake
# 阿波罗核心板无内置调试器，需外接 ST-Link 或 JLink

board_runner_args(jlink "--device=STM32H743II" "--speed=4000")
board_runner_args(openocd "--target=stm32h7x")
board_runner_args(pyocd "--target=stm32h743iitx")

include(${ZEPHYR_BASE}/boards/common/openocd.board.cmake)
include(${ZEPHYR_BASE}/boards/common/jlink.board.cmake)
include(${ZEPHYR_BASE}/boards/common/pyocd.board.cmake)