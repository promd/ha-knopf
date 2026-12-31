"""Erzeugt components/board/lcd_init.h aus der ESPHome-Displaytabelle (MIT, github.com/esphome/esphome)."""
import ast, sys
src = open(sys.argv[1]).read()
for n in ast.walk(ast.parse(src)):
    if isinstance(n, ast.Call) and getattr(n.func, "id", "") == "DriverChip" and n.args and getattr(n.args[0], "value", "") == "JC3636W518V2":
        seq = next(k.value for k in n.keywords if k.arg == "initsequence")
print("/* Startsequenz des Displays, erzeugt mit tools/lcd_init.py aus ESPHome mipi_spi (MIT), Modell JC3636W518V2 */")
print("static const st77916_lcd_init_cmd_t LCD_INIT[] = {")
for e in seq.elts:
    v = [ast.literal_eval(x) for x in e.elts]
    print("    {0x%02X, (uint8_t[]){%s}, %d, 0}," % (v[0], ", ".join("0x%02X" % b for b in v[1:]) or "0", len(v) - 1))
print("};")
