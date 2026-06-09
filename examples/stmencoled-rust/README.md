# STM32G474 Rust example

The example targets NUCLEO-G474RE and uses the repository SSD1306 crate over
I2C1. It exercises text, UTF-8 Cyrillic, graphics, bitmaps, partial updates,
contrast, inversion, orientation, and power control. A local LibBEnc companion
module drives the interactive menu.

Build:

```sh
cargo build --release
```

Flash with a connected probe:

```sh
cargo run --release
```
