# Espressif chip pin data

`*.yaml` are copied unchanged from [espressif/esp-gpio-tool](https://github.com/espressif/esp-gpio-tool)
(`esp_gpio_tool_cli/targets/`), Apache-2.0, see `LICENSE` and `UPSTREAM_COMMIT`.
`esp32c5.yaml` is Verino's own until esp-gpio-tool has that chip.
Do not edit them here. Fixes go upstream; refresh with `python tools/update_espressif_data.py <path-to-esp-gpio-tool>`.
Board and module facts that this data does not contain live in `chipdata/boards/`.
