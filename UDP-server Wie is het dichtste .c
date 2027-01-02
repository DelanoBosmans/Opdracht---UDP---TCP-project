#define _WIN32_WINNT 0x0601

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <limits.h>

#pragma comment(lib, "Ws2_32.lib")

#define PORT 24042
#define MAX_PLAYERS 20

#define INITIAL_TIME 20
#define MIN_TIME 1
#define TIME_DECREASE 5

// ========================================
// STRUCTS
// ========================================

typedef struct {
    struct sockaddr_in address;
    int last_guess;
    int has_guessed;
    unsigned long guess_order;
} Player;

typedef struct {
    int secret_number;
    int min_number;
    int max_number;

    int number_of_players;
    int expected_players;

    int game_time;
    int use_timer;

    Player players[MAX_PLAYERS];

    unsigned long guess_counter;

    int high_score_valid;
    long long high_score_difference;
    int high_score_guess;
    struct sockaddr_in high_score_address;

    SOCKET server_socket;

} Game;


// ========================================
// FUNCTIEPROTOTYPES
// ========================================

int configure_game(Game* game);
SOCKET initialization(void);
void execution(Game* game);
void cleanup(Game* game);

int find_player(Game* game, struct sockaddr_in* address);

void send_message(
    SOCKET socket,
    struct sockaddr_in* address,
    const char* message
);

int receive_guess(
    char* buffer,
    int bytes_received,
    int min_number,
    int max_number,
    int* guess
);

int all_players_guessed(Game* game);
void reset_players(Game* game);
void clear_socket_buffer(SOCKET server_socket);

int determine_winner(Game* game);

void update_highscore(Game* game, int winner_index);
void show_highscore(Game* game);
void show_result(Game* game, int winner_index);


// ========================================
// MAIN
// ========================================

int main(void) {

    WSADATA wsa_data;

    Game game = {0};

    srand((unsigned int)time(NULL));

    printf("=================================\n");
    printf("       WIE IS HET DICHTSTE?\n");
    printf("=================================\n\n");

    if (!configure_game(&game)) {
        return 1;
    }

    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {

        printf("WSAStartup mislukt.\n");
        return 1;
    }

    game.server_socket = initialization();

    if (game.server_socket == INVALID_SOCKET) {

        WSACleanup();
        return 1;
    }

    execution(&game);

    cleanup(&game);

    WSACleanup();

    return 0;
}


// ========================================
// SPEL INSTELLEN
// ========================================

int configure_game(Game* game) {

    char timer_choice;

    printf("Geef het minimum getal: ");

    if (scanf("%d", &game->min_number) != 1) {
        printf("Ongeldige invoer.\n");
        return 0;
    }

    printf("Geef het maximum getal: ");

    if (scanf("%d", &game->max_number) != 1) {
        printf("Ongeldige invoer.\n");
        return 0;
    }

    while (game->min_number >= game->max_number ||
           (long long)game->max_number -
           game->min_number + 1 > 32768) {

        printf("\nOngeldig bereik. Probeer opnieuw.\n");

        printf("Minimum: ");
        if (scanf("%d", &game->min_number) != 1) return 0;

        printf("Maximum: ");
        if (scanf("%d", &game->max_number) != 1) return 0;
    }

    printf("\nHoeveel spelers nemen deel? (1-%d): ",
           MAX_PLAYERS);

    if (scanf("%d", &game->expected_players) != 1 ||
        game->expected_players < 1 ||
        game->expected_players > MAX_PLAYERS) {

        printf("Ongeldig aantal spelers.\n");
        return 0;
    }

    printf("\nWil je met een timer spelen?\n");
    printf("J = Ja, extra moeilijkheid\n");
    printf("N = Nee, zonder timer\n");
    printf("Keuze: ");

    if (scanf(" %c", &timer_choice) != 1) {
        printf("Ongeldige invoer.\n");
        return 0;
    }

    if (timer_choice == 'J' || timer_choice == 'j') {

        game->use_timer = 1;
        game->game_time = INITIAL_TIME;

        printf("\nTimer ingeschakeld!\n");
        printf("Je start met %d seconden.\n", INITIAL_TIME);
    }
    else if (timer_choice == 'N' || timer_choice == 'n') {

        game->use_timer = 0;
        game->game_time = INITIAL_TIME;

        printf("\nTimer uitgeschakeld!\n");
        printf("Er is geen tijdslimiet.\n");
    }
    else {

        printf("\nOngeldige keuze.\n");
        return 0;
    }

    return 1;
}


// ========================================
// SPELER ZOEKEN
// ========================================

int find_player(Game* game, struct sockaddr_in* address) {

    for (int i = 0; i < game->number_of_players; i++) {

        if (game->players[i].address.sin_addr.s_addr ==
                address->sin_addr.s_addr &&
            game->players[i].address.sin_port ==
                address->sin_port) {

            return i;
        }
    }

    return -1;
}


// ========================================
// BERICHT VERSTUREN
// ========================================

void send_message(
    SOCKET socket,
    struct sockaddr_in* address,
    const char* message
) {

    sendto(
        socket,
        message,
        (int)strlen(message),
        0,
        (struct sockaddr*)address,
        sizeof(*address)
    );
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

    if (bind(
            server_socket,
            (struct sockaddr*)&server_address,
            sizeof(server_address)
        ) == SOCKET_ERROR) {

        printf("Bind mislukt.\n");

        closesocket(server_socket);

        return INVALID_SOCKET;
    }

    printf("\nUDP-server gestart op poort %d.\n", PORT);

    return server_socket;
}


// ========================================
// GOK CONTROLEREN
// ========================================

int receive_guess(
    char* buffer,
    int bytes_received,
    int min_number,
    int max_number,
    int* guess
) {

    char* end_pointer;

    long value;

    if (bytes_received <= 0) {
        return 0;
    }

    buffer[bytes_received] = '\0';

    errno = 0;

    value = strtol(buffer, &end_pointer, 10);

    while (*end_pointer == ' ' ||
           *end_pointer == '\r' ||
           *end_pointer == '\n' ||
           *end_pointer == '\t') {

        end_pointer++;
    }

    if (buffer == end_pointer ||
        *end_pointer != '\0' ||
        errno == ERANGE ||
        value < min_number ||
        value > max_number ||
        value < INT_MIN ||
        value > INT_MAX) {

        return 0;
    }

    *guess = (int)value;

    return 1;
}


// ========================================
// CONTROLEREN OF IEDEREEN GEGOKT HEEFT
// ========================================

int all_players_guessed(Game* game) {

    if (game->number_of_players < game->expected_players) {
        return 0;
    }

    for (int i = 0; i < game->number_of_players; i++) {

        if (!game->players[i].has_guessed) {
            return 0;
        }
    }

    return 1;
}


// ========================================
// SPELERS RESETTEN
// ========================================

void reset_players(Game* game) {

    game->guess_counter = 0;

    // BELANGRIJK:
    // number_of_players NIET op nul zetten.
    // Dezelfde spelers blijven geregistreerd.

    for (int i = 0; i < game->number_of_players; i++) {

        game->players[i].has_guessed = 0;

        game->players[i].last_guess = 0;

        game->players[i].guess_order = 0;
    }
}


// ========================================
// OUDE UDP-PAKKETTEN VERWIJDEREN
// ========================================

void clear_socket_buffer(SOCKET server_socket) {

    fd_set readfds;

    struct timeval timeout;

    char buffer[100];

    struct sockaddr_in client_address;

    int address_length;

    while (1) {

        FD_ZERO(&readfds);

        FD_SET(server_socket, &readfds);

        timeout.tv_sec = 0;
        timeout.tv_usec = 0;

        int result = select(
            0,
            &readfds,
            NULL,
            NULL,
            &timeout
        );

        if (result <= 0) {
            break;
        }

        address_length = sizeof(client_address);

        recvfrom(
            server_socket,
            buffer,
            sizeof(buffer),
            0,
            (struct sockaddr*)&client_address,
            &address_length
        );
    }
}


// ========================================
// WINNAAR BEPALEN
// ========================================

int determine_winner(Game* game) {

    int winner_index = -1;

    long long smallest_difference = LLONG_MAX;

    for (int i = 0; i < game->number_of_players; i++) {

        if (game->players[i].has_guessed) {

            long long difference =
                llabs(
                    (long long)game->players[i].last_guess -
                    game->secret_number
                );

            if (difference < smallest_difference) {

                smallest_difference = difference;

                winner_index = i;
            }
            else if (difference == smallest_difference &&
                     winner_index != -1) {

                if (game->players[i].guess_order <
                    game->players[winner_index].guess_order) {

                    winner_index = i;
                }
            }
        }
    }

    return winner_index;
}


// ========================================
// HIGHSCORE BIJWERKEN
// ========================================

void update_highscore(Game* game, int winner_index) {

    if (winner_index == -1) {
        return;
    }

    long long difference =
        llabs(
            (long long)game->players[winner_index].last_guess -
            game->secret_number
        );

    if (!game->high_score_valid ||
        difference < game->high_score_difference) {

        game->high_score_valid = 1;

        game->high_score_difference = difference;

        game->high_score_guess =
            game->players[winner_index].last_guess;

        game->high_score_address =
            game->players[winner_index].address;

        printf("\nNieuwe high-score!\n");

        show_highscore(game);
    }
}


// ========================================
// HIGHSCORE TONEN
// ========================================

void show_highscore(Game* game) {

    if (!game->high_score_valid) {

        printf("Er is nog geen high-score.\n");

        return;
    }

    printf("\n========== HIGHSCORE ==========\n");

    printf("Gok: %d\n", game->high_score_guess);

    printf("Afstand: %lld\n",
           game->high_score_difference);

    printf("IP-adres: %s\n",
           inet_ntoa(game->high_score_address.sin_addr));

    printf("UDP-poort: %d\n",
           ntohs(game->high_score_address.sin_port));

    printf("===============================\n");
}


// ========================================
// RESULTAAT TONEN
// ========================================

void show_result(Game* game, int winner_index) {

    printf("\n=================================\n");
    printf("             RESULTAAT\n");
    printf("=================================\n");

    printf("Het geheime getal was: %d\n",
           game->secret_number);

    if (winner_index == -1) {

        printf("\nNiemand heeft gegokt.\n");

        return;
    }

    Player* winner = &game->players[winner_index];

    long long difference =
        llabs(
            (long long)winner->last_guess -
            game->secret_number
        );

    printf("\nWinnaar: speler %d\n", winner_index + 1);

    printf("Gok: %d\n", winner->last_guess);

    printf("Afstand: %lld\n", difference);

    printf("IP-adres: %s\n",
           inet_ntoa(winner->address.sin_addr));

    printf("UDP-poort: %d\n",
           ntohs(winner->address.sin_port));
}


// ========================================
// SPEL UITVOEREN
// ========================================

void execution(Game* game) {

    char buffer[100];

    while (1) {

        // Oude pakketten verwijderen bij een nieuwe ronde.

        clear_socket_buffer(game->server_socket);

        // Nieuw geheim getal kiezen.

        game->secret_number =
            game->min_number +
            rand() % (
                game->max_number -
                game->min_number + 1
            );

        printf("\n=================================\n");
        printf("              START!\n");
        printf("=================================\n");

        printf("Het geheime getal is gekozen.\n");

        printf("Aantal spelers: %d\n",
               game->expected_players);

        if (game->use_timer) {

            printf("Je hebt %d seconden om te gokken.\n",
                   game->game_time);
        }
        else {

            printf("Geen tijdslimiet!\n");

            printf("De server wacht tot iedereen gegokt heeft.\n");
        }

        // Spelers klaarmaken voor nieuwe ronde.

        reset_players(game);

        ULONGLONG start_time = GetTickCount64();

        // ========================================
        // GOKKEN ONTVANGEN
        // ========================================

        while (1) {

            if (game->use_timer) {

                ULONGLONG elapsed =
                    GetTickCount64() - start_time;

                ULONGLONG total_time =
                    (ULONGLONG)game->game_time * 1000;

                if (elapsed >= total_time) {

                    printf("\nDe tijd is om!\n");

                    break;
                }

                ULONGLONG remaining =
                    total_time - elapsed;

                fd_set readfds;

                struct timeval timeout;

                FD_ZERO(&readfds);

                FD_SET(game->server_socket, &readfds);

                timeout.tv_sec =
                    (long)(remaining / 1000);

                timeout.tv_usec =
                    (long)((remaining % 1000) * 1000);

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

            // Bericht ontvangen.

            struct sockaddr_in client_address;

            int client_address_length =
                sizeof(client_address);

            int bytes_received = recvfrom(
                game->server_socket,
                buffer,
                sizeof(buffer) - 1,
                0,
                (struct sockaddr*)&client_address,
                &client_address_length
            );

            if (bytes_received == SOCKET_ERROR) {

                int error_code = WSAGetLastError();

                printf("Ontvangen mislukt. Foutcode: %d\n",
                       error_code);

                break;
            }

            // Deadline opnieuw controleren.

            if (game->use_timer &&
                GetTickCount64() - start_time >=
                (ULONGLONG)game->game_time * 1000) {

                printf("\nDe tijd is om!\n");

                break;
            }

            // Gok controleren.

            int guess;

            if (!receive_guess(
                    buffer,
                    bytes_received,
                    game->min_number,
                    game->max_number,
                    &guess
                )) {

                send_message(
                    game->server_socket,
                    &client_address,
                    "Ongeldige gok!"
                );

                continue;
            }

            // Speler zoeken.

            int player_index =
                find_player(game, &client_address);

            // Nieuwe speler toevoegen.

            if (player_index == -1) {

                if (game->number_of_players >=
                    game->expected_players) {

                    send_message(
                        game->server_socket,
                        &client_address,
                        "Maximum aantal spelers bereikt."
                    );

                    continue;
                }

                player_index = game->number_of_players;

                game->players[player_index].address =
                    client_address;

                game->players[player_index].has_guessed = 0;

                game->players[player_index].last_guess = 0;

                game->players[player_index].guess_order = 0;

                game->number_of_players++;

                printf("Nieuwe speler geregistreerd: speler %d.\n",
                       player_index + 1);
            }

            // Controleren of speler al gegokt heeft.

            if (game->players[player_index].has_guessed) {

                send_message(
                    game->server_socket,
                    &client_address,
                    "Je hebt al gegokt!"
                );

                continue;
            }

            // Gok opslaan.

            game->players[player_index].last_guess = guess;

            game->players[player_index].has_guessed = 1;

            game->guess_counter++;

            game->players[player_index].guess_order =
                game->guess_counter;

            printf("Speler %d gokte: %d\n",
                   player_index + 1,
                   guess);

            send_message(
                game->server_socket,
                &client_address,
                "Gok ontvangen!"
            );

            // Controleren of iedereen gegokt heeft.

            if (all_players_guessed(game)) {

                printf("\nIedereen heeft gegokt!\n");

                break;
            }
        }

        // ========================================
        // WINNAAR BEPALEN
        // ========================================

        int winner_index = determine_winner(game);

        show_result(game, winner_index);

        // ========================================
        // RESULTAAT NAAR SPELERS STUREN
        // ========================================

        for (int i = 0; i < game->number_of_players; i++) {

            if (i == winner_index) {

                send_message(
                    game->server_socket,
                    &game->players[i].address,
                    "You won !"
                );
            }
            else {

                send_message(
                    game->server_socket,
                    &game->players[i].address,
                    "You lost !"
                );
            }
        }

        // High-score bijwerken.

        update_highscore(game, winner_index);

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

            if (game->use_timer &&
                game->game_time > MIN_TIME) {

                game->game_time -= TIME_DECREASE;

                if (game->game_time < MIN_TIME) {

                    game->game_time = MIN_TIME;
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

void cleanup(Game* game) {

    closesocket(game->server_socket);

    printf("\nServer afgesloten.\n");
}