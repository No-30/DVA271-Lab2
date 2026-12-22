#define _POSIX_C_SOURCE 200809L

#include "ltr303.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/select.h>
#include <unistd.h>

// Registerkoderna i ordning efter faktisk integrationstid, kortast först.
static const uint8_t integration_codes[] = {1, 0, 4, 2, 5, 6, 7, 3};
// De sex unika mättakterna, från 50 ms till 2 s.
static const uint8_t measurement_codes[] = {0, 1, 2, 3, 4, 5};
// Gain-koderna 4 och 5 är reserverade av sensorn och hoppas över i menyn.
static const uint8_t gain_codes[] = {0, 1, 2, 3, 6, 7};

// Indexet i tabellerna motsvarar kodvärdet i sensorns register.
static const uint16_t integration_time_ms[8] = {
    100, 50, 200, 400, 150, 250, 300, 350
};
static const uint16_t measurement_rate_ms[8] = {
    50, 100, 200, 500, 1000, 2000, 2000, 2000
};
static const char *gain_names[8] = {
    "1x", "2x", "4x", "8x", "reserverad", "reserverad", "48x", "96x"
};

// Gemensam typ för funktioner som skriver en registerkod till sensorn.
typedef int32_t (*setting_writer)(uint8_t);

// Skriver ut nuvarande koder och de val som användaren kan göra.
static void print_menu(uint8_t integration_code, uint8_t measurement_code,
                       uint8_t gain_code)
{
    printf("\nLTR-303 - aktuella inställningar\n");
    printf("Integrationstid: %u ms (kod %u)\n",
           (unsigned)integration_time_ms[integration_code],
           (unsigned)integration_code);
    printf("Mättakt: %u ms (kod %u)\n",
           (unsigned)measurement_rate_ms[measurement_code],
           (unsigned)measurement_code);
    printf("Gain: %s (kod %u)\n", gain_names[gain_code], (unsigned)gain_code);
    puts("\n1. Visa ljusdata (CH0/CH1)");
    puts("2. Öka integrationstiden");
    puts("3. Minska integrationstiden");
    puts("4. Öka mättakten");
    puts("5. Minska mättakten");
    puts("6. Öka gain");
    puts("7. Minska gain");
    puts("8. Visa ljusdatan kontinuerligt");
    puts("9. Återställ sensorn till standardinställningar");
    puts("0. Avsluta");
    printf("Val: ");
    fflush(stdout);
}

// Läser ett helt menyval och sparar det via choice. Returnerar 1 vid giltig
// inmatning, 0 vid EOF och -1 om raden inte innehåller ett heltal.
static int read_menu_choice(long *choice)
{
    // En buffert behövs eftersom användaren skriver in valet som en textrad.
    char input[64];
    if (fgets(input, sizeof(input), stdin) == NULL) {
        return 0;
    }

    // strtol lämnar end vid första tecknet som inte ingår i heltalet.
    char *end;
    errno = 0;
    long parsed = strtol(input, &end, 10);
    while (isspace((unsigned char)*end)) {
        ++end;
    }
    if (errno == ERANGE || end == input || *end != '\0') {
        return -1;
    }

    *choice = parsed;
    return 1;
}

// Letar upp nästa kod efter current. direction är +1 eller -1; codes anger
// ordningen och next får den nya koden. Returnerar 0 vid gränsen och -1
// om current inte finns bland de tillåtna koderna.
static int next_code(uint8_t current, const uint8_t *codes, size_t count,
                     int direction, uint8_t *next)
{
    // index är kodens plats i den sorterade listan.
    for (size_t index = 0; index < count; ++index) {
        if (codes[index] == current) {
            // Räkna ut var nästa kod ligger, utan att gå utanför listan.
            long next_index = (long)index + direction;
            if (next_index < 0 || (size_t)next_index >= count) {
                return 0;
            }
            *next = codes[next_index];
            return 1;
        }
    }
    return -1;
}

// Ändrar en inställning ett steg i codes. För tider kontrolleras att
// mättakten inte blir kortare än integrationstiden; NULL-pekare betyder
// att inställningen inte påverkar tiderna (gain).
// write_setting skriver den nya koden. Returnerar -1 om skrivningen eller
// den aktuella inställningen är felaktig, annars 0.
static int adjust_setting(const char *name, uint8_t *current_code,
                          const uint8_t *codes, size_t code_count,
                          int direction, setting_writer write_setting,
                          uint8_t *integration_code,
                          uint8_t *measurement_code)
{
    // requested_code blir nästa kod först efter att gränserna kontrollerats.
    uint8_t requested_code;
    int step = next_code(*current_code, codes, code_count, direction,
                         &requested_code);
    if (step == 0) {
        printf("%s är redan vid gränsen.\n", name);
        return 0;
    }
    if (step < 0) {
        fprintf(stderr, "Ogiltig aktuell kod för %s.\n", name);
        return -1;
    }

    if (integration_code != NULL && measurement_code != NULL) {
        // Beräkna den tänkta kombinationen innan något skrivs till sensorn.
        uint8_t new_integration = current_code == integration_code
                                      ? requested_code
                                      : *integration_code;
        uint8_t new_measurement = current_code == measurement_code
                                      ? requested_code
                                      : *measurement_code;
        if (measurement_rate_ms[new_measurement] <
            integration_time_ms[new_integration]) {
            printf("Mättakten måste vara minst %u ms.\n",
                   (unsigned)integration_time_ms[new_integration]);
            return 0;
        }
    }

    if (write_setting(requested_code) < 0) {
        perror(name);
        return -1;
    }

    *current_code = requested_code;
    printf("%s ändrad till kod %u.\n", name, (unsigned)requested_code);
    return 0;
}

// Returnerar 0 om båda kanalerna kunde läsas, annars -1.
static int show_sensor_data(void)
{
    // Båda kanalerna är råa 16-bitars värden; de är inte omräknade till lux.
    uint16_t ch0 = sample_data_ch0();
    if (errno != 0) {
        perror("Läsning av CH0");
        return -1;
    }

    uint16_t ch1 = sample_data_ch1();
    if (errno != 0) {
        perror("Läsning av CH1");
        return -1;
    }

    printf("CH0 (synligt ljus + IR): %" PRIu16
           "   CH1 (IR): %" PRIu16 "\n", ch0, ch1);
    return 0;
}

// Visar ett mätvärde per mättakt. select() väntar på Enter under tiden,
// så användaren kan återvända till menyn utan att stoppa programmet.
// Returnerar 0 vid Enter/EOF och -1 vid läsfel.
static int show_sensor_data_continuously(uint8_t measurement_code)
{
    puts("Visar ljusdatan. Tryck Enter för att återgå till menyn.");

    while (1) {
        if (show_sensor_data() < 0) {
            return -1;
        }

        // Välj väntetid utifrån den mättakt som sensorn använder just nu.
        uint16_t interval_ms = measurement_rate_ms[measurement_code];
        struct timeval timeout = {
            .tv_sec = interval_ms / 1000,
            .tv_usec = (interval_ms % 1000) * 1000
        };
        // select() bevakar tangentbordet medan nästa mätning väntar.
        fd_set input;
        FD_ZERO(&input);
        FD_SET(STDIN_FILENO, &input);

        int input_ready = select(STDIN_FILENO + 1, &input, NULL, NULL, &timeout);
        if (input_ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("Väntan på nästa mätning");
            return -1;
        }
        if (input_ready > 0) {
            // Läs raden som väckte select() och gå tillbaka till huvudmenyn.
            char line[64];
            if (fgets(line, sizeof(line), stdin) == NULL) {
                return 0;
            }
            return 0;
        }
    }
}

int main(void)
{
    // Initieringen öppnar I2C-adaptern och ställer sensorns standardvärden.
    if (init(1) < 0) {
        perror("Initiering av LTR-303");
        return 1;
    }

    // Håll reda på de senast skrivna koderna så menyn kan visa och ändra dem.
    // Standardvärdena motsvarar 100 ms, 500 ms och gain 1x.
    uint8_t integration_code = 0;
    uint8_t measurement_code = 3;
    uint8_t gain_code = 0;

    /*while (1) {
        print_menu(integration_code, measurement_code, gain_code);

        // choice är menyvalet; input_status skiljer EOF från felaktig text.
        long choice;
        int input_status = read_menu_choice(&choice);
        if (input_status == 0) {
            putchar('\n');
            break;
        }
        if (input_status < 0) {
            puts("Skriv ett menyval med siffror.");
            continue;
        }

        // result blir negativt när ett menyval stöter på ett I2C-fel.
        int result = 0;
        switch (choice) {
        case 1:
            result = show_sensor_data();
            break;
        case 2:
            result = adjust_setting("Integrationstid", &integration_code,
                                    integration_codes,
                                    sizeof(integration_codes) /
                                        sizeof(integration_codes[0]), 1,
                                    set_integration_time, &integration_code,
                                    &measurement_code);
            break;
        case 3:
            result = adjust_setting("Integrationstid", &integration_code,
                                    integration_codes,
                                    sizeof(integration_codes) /
                                        sizeof(integration_codes[0]), -1,
                                    set_integration_time, &integration_code,
                                    &measurement_code);
            break;
        case 4:
            result = adjust_setting("Mättakt", &measurement_code,
                                    measurement_codes,
                                    sizeof(measurement_codes) /
                                        sizeof(measurement_codes[0]), 1,
                                    set_measurement_rate, &integration_code,
                                    &measurement_code);
            break;
        case 5:
            result = adjust_setting("Mättakt", &measurement_code,
                                    measurement_codes,
                                    sizeof(measurement_codes) /
                                        sizeof(measurement_codes[0]), -1,
                                    set_measurement_rate, &integration_code,
                                    &measurement_code);
            break;
        case 6:
            result = adjust_setting("Gain", &gain_code, gain_codes,
                                    sizeof(gain_codes) / sizeof(gain_codes[0]),
                                    1, set_gain, NULL, NULL);
            break;
        case 7:
            result = adjust_setting("Gain", &gain_code, gain_codes,
                                    sizeof(gain_codes) / sizeof(gain_codes[0]),
                                    -1, set_gain, NULL, NULL);
            break;
        case 8:
            result = show_sensor_data_continuously(measurement_code);
            break;
        case 9:
            result = reset_sensor();
            if (result == 0) {
                integration_code = 0;
                measurement_code = 3;
                gain_code = 0;
                puts("Sensorn återställd till standardinställningar.");
            } else {
                perror("Återställning av LTR-303");
            }
            break;
        case 0:
            return 0;
        default:
            puts("Okänt menyval.");
            break;
        }

        if (result < 0) {
            return 1;
        }
    }*/
    int16_t ch0, ch1;

    while(1) {
        
        ch0 = sample_data_ch0();
        ch1 = sample_data_ch1();
        if(data_valid() < 0) {
            perror("Läsning av CH0 eller CH1");
            return 1;
        }

        if(ch0 < 1000 || ch1 < 1000) {
            if(gain_code < 7) {
                if(gain_code == 3) {
                    gain_code += 2;
                }
                else{
                    gain_code++;
                }
                
                set_gain(gain_code);
            }
        }
        else if(ch0 > 3000 || ch1 > 3000) {
            if(gain_code < 7) {
                if(gain_code == 5) {
                    gain_code -= 2;
                }
                else{
                    gain_code--;
                }
                
                set_gain(gain_code);
            }
        }
        printf("CH0: %d, CH1: %d, Gain: %s\n", ch0, ch1, gain_names[gain_code]);
        if (ch0 == UINT16_MAX || ch1 == UINT16_MAX) {
            perror("Läsning av CH0 eller CH1");
            return 1;
        }
        /*if (show_sensor_data() < 0) {
            return 1;
        }*/
        sleep(1);
    }

    return 0;
}
