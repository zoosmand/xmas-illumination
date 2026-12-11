# Naming conventions

This document defines the preferred naming style for project-owned code in
`Core`, `App`, and `Tests`. Imported CMSIS and ST code keeps its upstream
style.

The conventions describe the target style. Existing names are changed only in
dedicated refactoring work, because renaming an API can affect several modules.

## General rules

- Use English names that describe purpose rather than implementation detail.
- Spell out words unless an abbreviation is established in the hardware or
  protocol documentation.
- Keep hardware names in their canonical form: `DMA`, `EEPROM`, `FT24C04`,
  `GPIO`, `I2C`, `RGB`, `SPI`, `UART`, and `WS2812`.
- Include units in names when the type alone does not make them clear, for
  example `periodMs`, `durationMs`, or `resetIntervalUs`.
- Avoid new identifiers beginning with an underscore. C reserves several such
  forms for the implementation.
- Use fixed-width integer types from `<stdint.h>` for hardware registers,
  serialized data, and bytecode fields.
- Use one term consistently for one concept. Prefer `Init`, `Read`, `Write`,
  `Measure`, `Get`, `Set`, `Lock`, `Unlock`, `Register`, and `Report`.

## Files and modules

- Use lowercase `snake_case` file names: `framebuffer.c`.
- Give a public header the same base name as its implementation file.
- Startup, board configuration, and hardware-dependent drivers belong in
  `Core`; portable application logic belongs in `App`; host-side tests belong
  in `Tests`.

## Functions

- Public functions use `PascalCase` with a module prefix:
  `RgbFramebuffer_Init`, `Heartbeat_Process`, `System_GetTick`.
- Private functions use `camelCase` with a module prefix:
  `rgbFramebuffer_ScaleChannel`.
- Use an underscore between the module name and the operation for new public
  APIs.
- Use verbs for operations and nouns only for accessors that return an object.
- An `Init` function initializes hardware or module state and does not
  perform periodic work. Periodic cooperative work uses `Process`, for example
  `Heartbeat_Process`.
- A `Get` function does not transfer ownership of returned storage unless its
  documentation explicitly says otherwise.
- Boolean predicates should begin with `Is`, `Has`, or `Can`.

## Types and enumerators

- Public typedef names use `PascalCase` and end in `_TypeDef`:
  `RgbColor_TypeDef`.
- Structure names describe one object; collection names describe the contained
  set.
- Enum constants and bit flags use uppercase `SNAKE_CASE` with a module prefix:
  `VM_ERROR_INVALID_OPCODE`.
- Structure members and function parameters use `camelCase`.
- New code should not introduce `_t` typedef names because POSIX reserves many
  names with that suffix.

## Variables and constants

- Local variables and parameters use `camelCase`.
- File-local variables use `camelCase`; their `static` storage already conveys
  privacy.
- Compile-time constants and macros use uppercase `SNAKE_CASE`.
- Macros that behave like functions use uppercase `SNAKE_CASE` and parenthesize
  every parameter and the complete expression.
- Variables shared with interrupt handlers are declared `volatile` and named
  for the shared object, for example `systemTickMs`.

## Documentation

Document every project-owned function where it is declared. Document a private
function immediately above its definition or prototype. Do not duplicate a
complete public API description in both the header and source file.

Function documentation uses this form:

```c
/**
  * @brief Read a byte range from the external EEPROM.
  * @param address (uint16_t) First EEPROM byte address, 0 to 511.
  * @param data (uint8_t*) Output buffer; must not be NULL.
  * @param length (uint16_t) Number of bytes to read.
  * @retval (ErrorStatus) SUCCESS when every byte was read.
  */
```

Use `@param` only for real parameters; omit it for a `void` parameter list.
Use `@retval` only for functions that return a value. State units, ownership,
valid ranges, nullability, blocking behavior, and task/interrupt restrictions
when they matter. State interrupt restrictions where relevant.

Structure documentation lists the purpose and meaning of every member:

```c
/**
  * @brief One RGB framebuffer pixel.
  * @param r (uint8_t) Red intensity, 0 to 255.
  * @param g (uint8_t) Green intensity, 0 to 255.
  * @param b (uint8_t) Blue intensity, 0 to 255.
  */
```

## Compatibility notes

Imported libraries retain their upstream APIs even where their style differs.
CMSIS and ST register names, such as `RCC->APB2ENR`, keep their datasheet
spelling so code remains directly traceable to the reference manual.
