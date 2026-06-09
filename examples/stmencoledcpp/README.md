# STM32G474 C++ example

This is the `stmencoledcpp` demonstration project for NUCLEO-G474RE. It uses
the repository copy of `cpp/include/SSD1306.hpp` and a local LibBEnc companion
header to demonstrate I2C initialization, UTF-8 text, display controls,
graphics, bitmaps, and encoder-driven menu interaction.

Build:

```sh
cmake --preset Debug
cmake --build --preset Debug
```

The generated firmware is `build/Debug/stmencoledcpp.elf`.
