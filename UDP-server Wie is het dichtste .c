#define _WIN32_WINNT 0x0601

#include <winsock2.h>
#include <ws2tcpip.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#pragma comment(lib, "Ws2_32.lib")

#define PORT 24042
#define MAX_PLAYERS 20

#define INITIAL_TIME 20
#define MIN_TIME 5
#define TIME_DECREASE 2

typedef struct {
    struct sockaddr_in address;
    int last_guess;
    int has_guessed;
} Player;

int secret_number;
int min_number;
int max_number;
int number_of_players = 0;
int expected_players;
int game_time = INITIAL_TIME;
int use_timer = 0;

Player players[MAX_PLAYERS];

SOCKET initialization(void);
void execution(SOCKET server_socket);
void cleanup(SOCKET server_socket);
int find_player(struct sockaddr_in address);


// ========================================
// MAIN
// ========================================

int main(void) {

    WSADATA wsa_data;
    SOCKET server_socket;
    char timer_choice;

    srand((unsigned int)time(NULL));

    printf("=================================\n");
    printf("       WIE IS HET DICHTSTE?\n");
    printf("=================================\n\n");

    // Minimum en maximum vragen

    printf("Geef het minimum getal: ");

    if (scanf("%d", &min_number) != 1) {
        printf("Ongeldige invoer.\n");
        return 1;
    }

    printf("Geef het maximum getal: ");

    if (scanf("%d", &max_number) != 1) {
        printf("Ongeldige invoer.\n");
        return 1;
    }

    while (min_number >= max_number ||
           (long long)max_number - min_number + 1 > 32768) {

        printf("\nOngeldig bereik. Probeer opnieuw.\n");

        printf("Minimum: ");
        if (scanf("%d", &min_number) != 1) return 1;

        printf("Maximum: ");
        if (scanf("%d", &max_number) != 1) return 1;
    }

    // Aantal spelers vragen

    printf("\nHoeveel spelers nemen deel? (1-%d): ",
           MAX_PLAYERS);

    if (scanf("%d", &expected_players) != 1 ||
        expected_players < 1 ||
        expected_players > MAX_PLAYERS) {

        printf("Ongeldig aantal spelers.\n");
        return 1;
    }

    // TIMERKEUZE

    printf("\nWil je met een timer spelen?\n");
    printf("J = Ja, extra moeilijkheid\n");
    printf("N = Nee, zonder timer\n");
    printf("Keuze: ");

    if (scanf(" %c", &timer_choice) != 1) {
        printf("Ongeldige invoer.\n");
        return 1;
    }

    if (timer_choice == 'J' || timer_choice == 'j') {

        use_timer = 1;

        printf("\nTimer ingeschakeld!\n");
        printf("Je start met %d seconden.\n", INITIAL_TIME);
    }
    else if (timer_choice == 'N' || timer_choice == 'n') {

        use_timer = 0;

        printf("\nTimer uitgeschakeld!\n");
        printf("Er is geen tijdslimiet.\n");
    }
    else {

        printf("\nOngeldige keuze. Server wordt afgesloten.\n");
        return 1;
    }

    // Winsock starten

    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {

        printf("WSAStartup mislukt.\n");
        return 1;
    }

    server_socket = initialization();

    if (server_socket == INVALID_SOCKET) {

        WSACleanup();
        return 1;
    }

    execution(server_socket);

    cleanup(server_socket);

    WSACleanup();

    return 0;
}


// ========================================
// SPELER ZOEKEN
// ========================================

int find_player(struct sockaddr_in address) {

    for (int i = 0; i < number_of_players; i++) {

        if (players[i].address.sin_addr.s_addr ==
                address.sin_addr.s_addr &&
            players[i].address.sin_port ==
                address.sin_port) {

            return i;
        }
    }

    return -1;
}


// ========================================
// SERVER INITIALISEREN
// ========================================

SOCKET initialization(void) {

    SOCKET server_socket;
    struct sockaddr_in server_address;

    server_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);

    if (server_socket == INVALID_SOCKET) {

        printf("Socket aanmaken mislukt.\n");
        return INVALID_SOCKET;
    }

    memset(&server_address, 0, sizeof(server_address));

    server_address.sin_family = AF_INET;
    server_address.sin_port = htons(PORT);
    server_address.sin_addr.s_addr = INADDR_ANY;

    if (bind(server_socket,
             (struct sockaddr*)&server_address,
             sizeof(server_address)) == SOCKET_ERROR) {

        printf("Bind mislukt.\n");

        closesocket(server_socket);

        return INVALID_SOCKET;
    }

    printf("\nUDP-server gestart op poort %d.\n", PORT);

    return server_socket;
}


// ========================================
// SPEL UITVOEREN
// ========================================

void execution(SOCKET server_socket) {

    char buffer[100];

    while (1) {

        // Nieuw geheim getal kiezen

        secret_number = min_number +
            rand() % (max_number - min_number + 1);

        printf("\n=================================\n");
        printf("        NIEUWE WEDSTRIJD\n");
        printf("=================================\n");

        printf("Het geheime getal is gekozen.\n");
        printf("Aantal spelers: %d\n", expected_players);

        if (use_timer) {

            printf("Je hebt %d seconden om te gokken.\n",
                   game_time);
        }
        else {

            printf("Geen tijdslimiet!\n");
            printf("De server wacht tot iedereen gegokt heeft.\n");
        }

        // Spelers resetten

        for (int i = 0; i < number_of_players; i++) {

            players[i].has_guessed = 0;
            players[i].last_guess = 0;
        }

        time_t start_time = time(NULL);
        int remaining_time = game_time;

        // Gokken ontvangen

        while (1) {

            // Alleen een timer gebruiken als J gekozen werd

            if (use_timer) {

                fd_set readfds;
                struct timeval timeout;

                FD_ZERO(&readfds);
                FD_SET(server_socket, &readfds);

                timeout.tv_sec = remaining_time;
                timeout.tv_usec = 0;

                int result = select(
                    0,
                    &readfds,
                    NULL,
                    NULL,
                    &timeout
                );

                if (result == SOCKET_ERROR) {

                    printf("Select mislukt.\n");
                    return;
                }

                if (result == 0) {

                    printf("\nDe tijd is om!\n");
                    break;
                }
            }

            // Bericht ontvangen

            struct sockaddr_in client_address;
            int client_address_length = sizeof(client_address);

            int bytes_received = recvfrom(
    server_socket,
    buffer,
    sizeof(buffer) - 1,
    0,
    (struct sockaddr*)&client_address,
    &client_address_length
);

if (bytes_received == SOCKET_ERROR) {

    int error_code = WSAGetLastError();

    printf("Ontvangen mislukt. Foutcode: %d\n", error_code);

    break;
}

            buffer[bytes_received] = '\0';

            // Gok omzetten naar een getal

            char* end_pointer;
            long guess = strtol(buffer, &end_pointer, 10);

            while (*end_pointer == ' ' ||
                   *end_pointer == '\r' ||
                   *end_pointer == '\n' ||
                   *end_pointer == '\t') {

                end_pointer++;
            }

            if (buffer == end_pointer ||
                *end_pointer != '\0' ||
                guess < min_number ||
                guess > max_number) {

                const char* message = "Ongeldige gok!";

                sendto(
                    server_socket,
                    message,
                    (int)strlen(message),
                    0,
                    (struct sockaddr*)&client_address,
                    sizeof(client_address)
                );

                continue;
            }

            // Speler zoeken

            int player_index = find_player(client_address);

            // Nieuwe speler toevoegen

            if (player_index == -1) {

                if (number_of_players >= expected_players) {

                    const char* message =
                        "Maximum aantal spelers bereikt.";

                    sendto(
                        server_socket,
                        message,
                        (int)strlen(message),
                        0,
                        (struct sockaddr*)&client_address,
                        sizeof(client_address)
                    );

                    continue;
                }

                player_index = number_of_players;

                players[player_index].address = client_address;
                players[player_index].has_guessed = 0;
                players[player_index].last_guess = 0;

                number_of_players++;

                printf("Nieuwe speler geregistreerd: speler %d.\n",
                       player_index + 1);
            }

            // Controleren of speler al gegokt heeft

            if (players[player_index].has_guessed) {

                const char* message = "Je hebt al gegokt!";

                sendto(
                    server_socket,
                    message,
                    (int)strlen(message),
                    0,
                    (struct sockaddr*)&client_address,
                    sizeof(client_address)
                );

                continue;
            }

            // Gok opslaan

            players[player_index].last_guess = (int)guess;
            players[player_index].has_guessed = 1;

            printf("Speler %d gokte: %ld\n",
                   player_index + 1, guess);

            const char* message = "Gok ontvangen!";

            sendto(
                server_socket,
                message,
                (int)strlen(message),
                0,
                (struct sockaddr*)&client_address,
                sizeof(client_address)
            );

            // Controleren of iedereen gegokt heeft

            int all_guessed = 1;

            if (number_of_players < expected_players) {
                all_guessed = 0;
            }

            for (int i = 0; i < number_of_players; i++) {

                if (!players[i].has_guessed) {

                    all_guessed = 0;
                    break;
                }
            }

            if (all_guessed) {

                printf("\nIedereen heeft gegokt!\n");
                break;
            }

            // Resterende tijd berekenen

            if (use_timer) {

                remaining_time = game_time -
                    (int)(time(NULL) - start_time);

                if (remaining_time < 0) {
                    remaining_time = 0;
                }
            }
        }

        // ========================================
        // WINNAAR BEPALEN
        // ========================================

        printf("\n=================================\n");
        printf("             RESULTAAT\n");
        printf("=================================\n");

        printf("Het geheime getal was: %d\n", secret_number);

        int smallest_difference = -1;
        int winner_found = 0;

        // Kleinste afstand zoeken

        for (int i = 0; i < number_of_players; i++) {

            if (players[i].has_guessed) {

                int difference = abs(
                    players[i].last_guess - secret_number
                );

                if (smallest_difference == -1 ||
                    difference < smallest_difference) {

                    smallest_difference = difference;
                    winner_found = 1;
                }
            }
        }

        // Winnaar(s) tonen

        if (winner_found) {

            printf("\nWinnaar(s):\n");

            for (int i = 0; i < number_of_players; i++) {

                if (players[i].has_guessed) {

                    int difference = abs(
                        players[i].last_guess - secret_number
                    );

                    if (difference == smallest_difference) {

                        printf(
                            "Speler %d wint met gok %d! Afstand: %d\n",
                            i + 1,
                            players[i].last_guess,
                            difference
                        );
                    }
                }
            }
        }
        else {

            printf("\nNiemand heeft gegokt.\n");
        }

        // Resultaat naar spelers sturen

        for (int i = 0; i < number_of_players; i++) {

            char result_message[150];

            if (players[i].has_guessed) {

                int difference = abs(
                    players[i].last_guess - secret_number
                );

                if (difference == smallest_difference) {

                    sprintf(
                        result_message,
                        "Je hebt gewonnen! Het getal was %d.",
                        secret_number
                    );
                }
                else {

                    sprintf(
                        result_message,
                        "Je hebt verloren. Het getal was %d.",
                        secret_number
                    );
                }
            }
            else {

                sprintf(
                    result_message,
                    "Je hebt niet gegokt. Het getal was %d.",
                    secret_number
                );
            }

            sendto(
                server_socket,
                result_message,
                (int)strlen(result_message),
                0,
                (struct sockaddr*)&players[i].address,
                sizeof(players[i].address)
            );
        }

        // ========================================
        // OPNIEUW SPELEN?
        // ========================================

        char keuze;

        printf("\nWil je nog een wedstrijd spelen?\n");
        printf("J = Ja\n");
        printf("N = Nee\n");
        printf("Keuze: ");

        if (scanf(" %c", &keuze) != 1) {

            printf("Invoer mislukt.\n");
            break;
        }

        if (keuze == 'N' || keuze == 'n') {

            printf("Het spel wordt afgesloten.\n");
            break;
        }
        else if (keuze == 'J' || keuze == 'j') {

            printf("\nNieuwe wedstrijd wordt voorbereid!\n");

            if (use_timer && game_time > MIN_TIME) {

                game_time -= TIME_DECREASE;

                if (game_time < MIN_TIME) {
                    game_time = MIN_TIME;
                }
            }
        }
        else {

            printf("Ongeldige keuze. Server wordt afgesloten.\n");
            break;
        }
    }
}


// ========================================
// SERVER AFSLUITEN
// ========================================

void cleanup(SOCKET server_socket) {

    closesocket(server_socket);

    printf("\nServer afgesloten.\n");
}