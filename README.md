# SSD1306 OLED Control Library

OLED display control library with Rust and C++ editions for embedded systems.

The library provides buffered and unbuffered drawing, text output, display
configuration, graphics primitives, and bitmap rendering over I2C or SPI.
The Rust edition is `no_std` and uses `embedded-hal` 1.x. The C++ edition uses
STM32 HAL or Arduino interfaces.

## Controller support

| Controller / geometry | Rust | C++ |
|---|---:|---:|
| SSD1306 128x32 | I2C, SPI | I2C, SPI |
| SSD1306 128x64 | I2C, SPI | I2C, SPI |
| SH1106 128x64 | I2C, buffered | Experimental type constant; SSD1306 path is the tested configuration |

The Rust enum keeps the historical `SSH1106_128x64` spelling for source
compatibility.

## Features

- Full or partial framebuffer updates.
- Optional zero-sized framebuffer for direct output.
- I2C command/data chunking and SPI data/command pin support.
- Cursor positioning at pixel Y coordinates.
- Font scale from 1 to 4.
- UTF-8 ASCII and Cyrillic text in Rust; UTF-8 Cyrillic conversion in C++.
- Automatic line wrapping and inverted text.
- Add, subtract, and replace drawing modes.
- Pixel, horizontal/vertical/arbitrary line, rectangle, rounded rectangle,
  circle, and bitmap operations.
- C++ Bezier drawing and raw-byte drawing helpers.
- Contrast, power, display inversion, and horizontal/vertical orientation.

## Repository layout

```text
.
├── Cargo.toml
├── rust/src/lib.rs
├── rust/src/ssd1306.rs
├── cpp/include/SSD1306.hpp
├── cpp/include/ssd1306.hpp
├── cpp/src/ssd1306.cpp
└── examples
    ├── stmencoled-rust
    └── stmencoledcpp
```

The C++ implementation is header-only. The lowercase header is a compatibility
wrapper. `cpp/src/ssd1306.cpp` is optional.

## Architecture

Rust separates transport from drawing:

- `OledInterface` defines command and data transfers.
- `I2cInterface` and `SpiInterface` adapt `embedded-hal` buses.
- `SsdOled<IF, BUFSIZE>` owns display state and an optional const-sized
  framebuffer.

C++ uses `SSD_OLED<Interface, TYPE, BUFFER, ...>` and selects I2C or SPI at
compile time from the HAL handle type.

Both implementations use column-major framebuffer storage:

```text
index = page + x * page_count
page = y / 8
```

Buffer sizes are 512 bytes for 128x32 and 1024 bytes for 128x64.

## Installation

### Rust

```toml
[dependencies]
ssd1306 = { package = "ssd1306-control", git = "https://github.com/ivixiz/ssd1306" }
embedded-hal = "1"
```

### C++

```cpp
#include <SSD1306.hpp>
```

Or with CMake:

```cmake
add_subdirectory(path/to/ssd1306)
target_link_libraries(your_target PRIVATE ssd1306::ssd1306)
```

## Minimal Rust example

```rust
use core::fmt::Write;
use ssd1306::{DisplayType, Fill, I2cInterface, SsdOled};

let interface = I2cInterface::new(i2c, 0x3C);
let mut oled = SsdOled::<_, 512>::new(
    interface,
    DisplayType::SSD1306_128x32,
);

oled.init()?;
oled.clear()?;
oled.set_cursor(0, 0)?;
write!(oled, "Value: {}", 42).ok();
oled.rect(0, 10, 50, 30, Fill::Stroke)?;
oled.update()?;
```

Use `SsdOled::<_, 0>` for direct, unbuffered output and
`SsdOled::<_, 1024>` for a 128x64 framebuffer.

## Minimal STM32 C++ example

```cpp
#include <SSD1306.hpp>

SSD_OLED<I2C_HandleTypeDef, SSD1306_128x32, OLED_BUFFER>
    oled(&hi2c1, 0x3C);

void appInit() {
    oled.init();
    oled.setContrast(0x7F);
}

void appDraw() {
    oled.clear();
    oled.setCursor(0, 0);
    oled.print("Hello");
    oled.rect(0, 10, 50, 30, OLED_STROKE);
    oled.update();
}
```

Call `init()` after HAL, GPIO, and I2C/SPI initialization.

## Initialization order

1. Configure clocks, GPIO, and the selected bus.
2. Construct the transport and display object.
3. Call `init`.
4. Optionally set contrast, orientation, text scale, and wrapping.
5. Draw into the framebuffer.
6. Call `update` or `update_region`.

The C++ I2C implementation buffers data writes internally. Public operations
that complete a frame call `flushData`; call it manually after low-level
`sendData` sequences.

## Rust API

### Display and drawing enums

`DisplayType`:

- `SSD1306_128x32`
- `SSD1306_128x64`
- `SSH1106_128x64`
- `buffer_size()` returns the required framebuffer size.

`Fill`:

- `Clear` clears the shape area.
- `Filled` fills the shape.
- `Stroke` draws only the outline.

`WriteMode`:

- `Add` ORs pixels into the destination.
- `Subtract` clears source pixels from the destination.
- `Replace` replaces destination bytes.

### `OledInterface`

Custom transports implement:

| Method | Parameters | Meaning |
|---|---|---|
| `send_commands` | command byte slice | Sends controller commands. |
| `send_data` | display byte slice | Sends display RAM data. |

The associated `Error` type is returned by all fallible driver methods.

### `I2cInterface<I>`

- `new(i2c, addr)` accepts an `embedded_hal::i2c::I2c` bus and 7-bit address.
- `release()` returns the owned bus.
- Commands and data are split into 127-byte payloads with the correct control
  prefix.

### `SpiInterface<S, DC>`

- `new(spi, dc)` accepts an `embedded_hal::spi::SpiDevice` and output pin.
- `release()` returns both objects.
- `SpiInterfaceError::Spi` and `DataCommand` distinguish failures.

### `SsdOled<IF, BUFSIZE>`

Construction and access:

| Method | Parameters | Meaning |
|---|---|---|
| `new` | interface, `DisplayType` | Constructs and validates buffer size. |
| `init` | none | Sends init sequence and clears display/buffer. |
| `interface`, `interface_mut` | none | Borrows transport. |
| `release` | none | Returns transport. |
| `buffer`, `buffer_mut` | none | Accesses active framebuffer bytes. |

Cursor, text, and frame operations:

| Method | Parameters | Meaning |
|---|---|---|
| `set_cursor` | x, pixel y | Sets drawing cursor. |
| `set_scale` | 1..4 | Sets font scale. |
| `home` | none | Cursor to `(0, 0)`. |
| `clear` | none | Fills with zero. |
| `fill` | byte | Fills display/buffer with a byte pattern. |
| `update` | none | Sends the complete framebuffer. |
| `update_region` | x0, y0, x1, y1 | Sends an inclusive clipped region. |
| `invert_text` | bool | Inverts future glyphs. |
| `auto_println` | bool | Enables automatic wrapping. |
| `set_text_mode` | `WriteMode` | Selects glyph compositing. |
| `print_char` | ASCII or CP1251 byte | Prints one byte glyph. |
| `print_str` | UTF-8 `str` | Prints text including Cyrillic and `ё`. |
| `is_end` | none | Reports cursor beyond display height. |

`SsdOled` implements `core::fmt::Write`, so `write!` can format text.
Transport errors are mapped to `core::fmt::Error` by that trait; call
`print_str` directly when the bus error must be preserved.

Display controls:

| Method | Parameter | Meaning |
|---|---|---|
| `set_power` | on/off | Display power command. |
| `set_contrast` | 0..255 | Segment contrast. |
| `flip_h` | bool | Horizontal segment remap. |
| `flip_v` | bool | Vertical COM scan direction. |
| `invert_display` | bool | Hardware whole-display inversion. |

Graphics:

| Method | Parameters |
|---|---|
| `dot` | x, y, on/off |
| `line_v` | x, y0, y1, on/off |
| `line_h` | y, x0, x1, on/off |
| `line` | x0, y0, x1, y1, on/off |
| `rect` | x0, y0, x1, y1, `Fill` |
| `circle` | center x/y, radius, `Fill` |
| `round_rect` | x0, y0, x1, y1, `Fill` |
| `draw_bitmap` | x, y, bytes, width, height, invert |
| `draw_bitmap_mode` | same plus `WriteMode` |

Bitmap data is page-major by source page:
`frame[source_page * width + column]`. Short input is ignored safely.

## C++ API

### Template and public state

```cpp
SSD_OLED<Interface, TYPE, BUFFER, CS, DC, RST>
```

- `Interface`: `I2C_HandleTypeDef` or `SPI_HandleTypeDef`.
- `TYPE`: `SSD1306_128x32`, `SSD1306_128x64`, or experimental
  `SSH1106_128x64`.
- `BUFFER`: `OLED_BUFFER` or `OLED_NO_BUFFER`.
- `CS`, `DC`, `RST`: compile-time pins for SPI.

Public members are `_CONN`, `_interface`, `_address`, `_bufSize`, and
`_oled_buffer`. Direct buffer access is supported for advanced drawing.

### Transport and lifecycle

| Method | Parameters | Meaning |
|---|---|---|
| constructor | interface pointer, address | Stores transport. |
| `init` | none | Initializes pins/controller and clears display. |
| `flushData` | none | Sends pending I2C data. |
| `sendData` | pointer, byte count, prefix | Low-level command/data transfer. |
| `writeData` | byte, Y offset, X offset, mode | Low-level buffered composition. |

### Frame, cursor, and text

- `setWindow(x0, page0, x1, page1)`
- `setWindowShift(x0, y0, width, height)`
- `setCursor(x, y)`
- `setScale(scale)`
- `fill(byte)`
- `clear()` and `clear(x0, y0, x1, y1)`
- `update()` and `update(x0, y0, x1, y1)`
- `home()`
- `autoPrintln(bool)`
- `invertText(bool)`
- `textMode(BUF_ADD | BUF_SUBTRACT | BUF_REPLACE)`
- `isEnd()`
- `getFont(character, column)`
- `write(byte)`

Unless `OLED_NO_PRINT` is defined, `SSD_OLED` inherits `Print` and exposes
`write`, `print`, `println`, and `printf` overloads for strings, characters,
integers, floating-point values, and formatted output.

### Graphics and display controls

- `dot`, `line`, `lineH`, `lineV`
- `rect`, `roundRect`, `circle`
- `bezier(points, point_count, density, fill)`
- `drawBitmap(x, y, data, width, height, invert, mode)`
- `drawByte`, `drawBytes`
- `setContrast`, `setPower`, `flipH`, `flipV`, `invert`

Coordinates are pixels. Region ends are inclusive unless the low-level
window method explicitly uses page coordinates.

### C++ compile-time settings

| Macro | Purpose |
|---|---|
| `OLED_NO_PRINT` | Removes text and `Print` support. |
| `OLED_IO_TIMEOUT` | HAL transfer timeout in milliseconds, default 50. |
| `OLED_SPI_SPEED` | SPI speed hint for Arduino paths. |
| `USE_ICONS7X7`, `USE_ICONS8X8` | Includes optional icon tables. |
| `USE_MICRO_WIRE` | Selects the lightweight Arduino I2C implementation. |

## Buffered and unbuffered behavior

Buffered mode supports read-modify-write pixel operations and should be used
for arbitrary graphics. Unbuffered controllers cannot read display RAM, so a
single-pixel operation replaces the complete destination byte. Text and
aligned byte output remain useful without a framebuffer.

## Supported platforms and compilers

Rust:

- Any `no_std` target with `embedded-hal` 1.x I2C/SPI/digital traits.
- Rust 1.81 or newer.
- Tested by the included STM32G474 example.

C++:

- STM32 HAL families WB, F0, F1, F3, F4, F7, G0, G4, H7, L0, L1, L4, L5,
  C0, and U5.
- Arduino-compatible AVR, ESP8266, and ESP32 environments represented by the
  inherited transport code.
- C++20 is recommended for STM32 compile-time pins.
- Tested with GNU Arm Embedded 13.3 on STM32G474.

## Examples and build

`examples/stmencoled-rust` demonstrates I2C initialization, text, UTF-8,
graphics, bitmaps, partial updates, display controls, and an encoder-driven
menu.

`examples/stmencoledcpp` provides the equivalent STM32Cube C++ application.

```sh
cargo test
cargo build --manifest-path examples/stmencoled-rust/Cargo.toml --release
cd examples/stmencoledcpp
cmake --preset Debug
cmake --build --preset Debug
```

## License

MIT. See [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
