# Programfunktioner

Programmet har dessa funktioner:

## `test.c` – användargränssnitt

- [`skip_spaces()`](test.c:18) – tar bort inledande mellanslag.
- [`gain_factor_to_code()`](test.c:26) – översätter gain-värde till registerkod.
- [`handle_command()`](test.c:40) – tolkar kommandon som `g` och `q`.
- [`read_commands()`](test.c:95) – läser kommandon från tangentbordet.
- [`main()`](test.c:169) – startar och avslutar hela programmet.

## `thread.c` – trådar och realtid

- [`add_ns()`](thread.c:48) – lägger till tid till en tidsdeadline.
- [`difference_ns()`](thread.c:56) – beräknar tidsskillnaden i nanosekunder.
- [`wait_for_period()`](thread.c:83) – väntar på nästa period.
- [`producer()`](thread.c:111) – läser ljusvärdena från sensorn.
- [`alarm_thread()`](thread.c:151) – kontrollerar om det är mörkt eller ljust.
- [`consumer()`](thread.c:181) – skriver ut mätvärden och gain.
- `workers_init()`, `workers_start()`, `workers_join()` och `workers_destroy()` – hanterar trådarnas livscykel.
- `workers_set_gain()` – ändrar sensorns gain.
- `workers_print_statistics()` – visar producer-latens och jitter.

## `ltr303.c` – I2C-sensordrivrutin

- [`read_byte()`](ltr303.c:22) – läser ett senseregister.
- [`write_byte()`](ltr303.c:39) – skriver till ett senseregister.
- [`update_bits()`](ltr303.c:56) – ändrar endast vissa bitar i ett register.
- [`init()`](ltr303.c:103) – öppnar I2C och initierar sensorn.
- `set_active()` och `set_inactive()` – aktiverar eller stänger av sensorn.
- `set_gain()` och `get_gain()` – ändrar eller läser gain.
- `has_new_data()` och `data_valid()` – kontrollerar sensordatan.
- `sample_data_ch0()` och `sample_data_ch1()` – läser ljussensorernas kanalvärden.
