# Symbols on Android

`make.py` writes `VeinImageSymbols.java`: which icon shows a symbol of SF Symbols, by its name, and the paths of the icons.
It takes the tables of the host for Windows, so that there is one list of names: `host/win/picture/symbol_names.cpp` has the
names, `symbol_paths.cpp` the paths of [Fluent UI System Icons](https://github.com/microsoft/fluentui-system-icons)
(MIT, see [THIRD_PARTY.md](../../../../THIRD_PARTY.md)). Android has no Segoe font, so the 156 rows that name one of its
signs there get a Fluent icon here:

- `segoe_rows.txt`: `CODE<TAB>fluent_name:r|f`, one row for each sign of Segoe the table uses.
- `extra_paths.txt`: `fluent_name:r|f<TAB>path`, the 111 icons `symbol_paths.cpp` does not have, on the same grid of 1200.
- `convert.py`: makes such a path of an SVG of Fluent's, 24 pixels large.

```sh
python3 -I host/android/draw/symbols/make.py host/win/picture/symbol_names.cpp host/win/picture/symbol_paths.cpp host/android/java/io/github/atresnjo/vein/VeinImageSymbols.java
```

`VeinImageSymbol.java` draws them, and puts names together that the table does not have.

These rows are only near what the sign showed: E755 orientation, E780 keyboard, E7F1 sim, E811 vehicle_car_parking,
E830 arrow_up_left, E83D shield, E852/E855/E857 battery_2/5/7, E8C1 text_font, E8FE scan_text, E93E/EC05 live,
E947 dismiss, E94A math_symbols, E958 cd, E962 keyboard_mouse, E971 to E974 plain chevrons, E980 math_formula, E9F3 scan,
EA80 lightbulb, EBC6 cast, EBDA people_community, EC34 text_edit_style, EC44 link, EFA9 person_voice,
E7C0/EB4D vehicle_subway, E7A6/E7A7 arrow_hook_up_right/left, E94E re_order, EABE video_background_effect.
