#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <inttypes.h>
#include <string.h>
#include <time.h>
#include <limits.h>
#include <errno.h>
#include <signal.h>

#ifdef _WIN32

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif

#include <winsock2.h>
#include <ws2tcpip.h>

typedef SOCKET socket_t;

#define CLOSE_SOCKET closesocket
#define INVALID_SOCKET_VALUE INVALID_SOCKET

#else

#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netdb.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>

typedef int socket_t;

#define CLOSE_SOCKET close
#define INVALID_SOCKET_VALUE (-1)

#endif

#define PORT "24042"
#define MAX_CLIENTS (FD_SETSIZE - 1)
#define MAX_HIGHSCORES 10
#define INPUT_SIZE 64


/* =========================================
   STRUCTS
   ========================================= */

typedef struct
{
    socket_t socket;
    int active;

    int32_t secret_number;
    uint32_t attempts;

    char input[INPUT_SIZE];
    size_t input_length;

    int overflow;
    int skip_lf;

    struct sockaddr_storage address;
    socklen_t address_length;

} Client;


typedef struct
{
    char ip[NI_MAXHOST];
    char port[NI_MAXSERV];

    uint32_t attempts;

} HighScore;


typedef struct
{
    int32_t min_number;
    int32_t max_number;

} GameConfig;


/* =========================================
   INITIALISATIE
   ========================================= */

void OSInit(void)
{
#ifdef _WIN32

    WSADATA wsaData;

    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0)
    {
        fprintf(stderr, "WSAStartup failed.\n");
        exit(EXIT_FAILURE);
    }

#else

    signal(SIGPIPE, SIG_IGN);

#endif
}


void OSCleanup(void)
{
#ifdef _WIN32
    WSACleanup();
#endif
}


void report_socket_error(const char *message)
{
#ifdef _WIN32

    fprintf(stderr, "%s: %d\n",
            message, WSAGetLastError());

#else

    perror(message);

#endif
}


/* =========================================
   DATA VERSTUREN
   ========================================= */

int send_all(socket_t socket,
             const char *data,
             size_t length)
{
    size_t total = 0;

    while (total < length)
    {
        int sent = send(
            socket,
            data + total,
            (int)(length - total),
            0
        );

        if (sent <= 0)
        {
            report_socket_error("send");
            return -1;
        }

        total += (size_t)sent;
    }

    return 0;
}


/* =========================================
   GETAL GENEREREN
   ========================================= */

int32_t generate_random_number(const GameConfig *config)
{
    uint64_t range =
        (uint64_t)(
            (int64_t)config->max_number -
            (int64_t)config->min_number
        ) + 1;

    return (int32_t)(
        (int64_t)config->min_number +
        (int64_t)((uint64_t)rand() % range)
    );
}


/* =========================================
   SERVER INITIALISEREN
   ========================================= */

socket_t initialization(void)
{
    struct addrinfo hints;
    struct addrinfo *result;
    struct addrinfo *iterator;

    socket_t server_socket = INVALID_SOCKET_VALUE;

    memset(&hints, 0, sizeof(hints));

    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags = AI_PASSIVE;

    int error = getaddrinfo(
        NULL,
        PORT,
        &hints,
        &result
    );

    if (error != 0)
    {
        fprintf(stderr, "getaddrinfo failed.\n");
        return INVALID_SOCKET_VALUE;
    }

    for (iterator = result;
         iterator != NULL;
         iterator = iterator->ai_next)
    {
        server_socket = socket(
            iterator->ai_family,
            iterator->ai_socktype,
            iterator->ai_protocol
        );

        if (server_socket == INVALID_SOCKET_VALUE)
            continue;

        int reuse = 1;

        setsockopt(
            server_socket,
            SOL_SOCKET,
            SO_REUSEADDR,
            (const char *)&reuse,
            sizeof(reuse)
        );

        if (bind(
            server_socket,
            iterator->ai_addr,
            (int)iterator->ai_addrlen
        ) == 0)
        {
            break;
        }

        CLOSE_SOCKET(server_socket);
        server_socket = INVALID_SOCKET_VALUE;
    }

    freeaddrinfo(result);

    if (server_socket == INVALID_SOCKET_VALUE)
    {
        report_socket_error("bind");
        return INVALID_SOCKET_VALUE;
    }

    if (listen(server_socket, SOMAXCONN) == SOCKET_ERROR)
    {
        report_socket_error("listen");
        CLOSE_SOCKET(server_socket);
        return INVALID_SOCKET_VALUE;
    }

    printf("\nServer listening on port %s...\n", PORT);

    return server_socket;
}


/* =========================================
   CLIENT TOEVOEGEN
   ========================================= */

int add_client(socket_t server_socket,
               Client clients[],
               const GameConfig *config)
{
    struct sockaddr_storage address;

    socklen_t address_length = sizeof(address);

    socket_t client_socket = accept(
        server_socket,
        (struct sockaddr *)&address,
        &address_length
    );

    if (client_socket == INVALID_SOCKET_VALUE)
    {
        report_socket_error("accept");
        return -1;
    }

    int index = -1;

    for (int i = 0; i < MAX_CLIENTS; i++)
    {
        if (!clients[i].active)
        {
            index = i;
            break;
        }
    }

    if (index == -1)
    {
        printf("Maximum number of clients reached.\n");
        CLOSE_SOCKET(client_socket);
        return -1;
    }

    Client *client = &clients[index];

    memset(client, 0, sizeof(Client));

    client->socket = client_socket;
    client->active = 1;

    client->address = address;
    client->address_length = address_length;

    client->secret_number =
        generate_random_number(config);

    printf("\nClient connected! Slot: %d\n", index);

    printf("Nieuw geheim getal toegewezen.\n");

    return index;
}


/* =========================================
   CLIENT VERWIJDEREN
   ========================================= */

void remove_client(Client *client)
{
    if (!client->active)
        return;

    CLOSE_SOCKET(client->socket);

    client->socket = INVALID_SOCKET_VALUE;
    client->active = 0;

    printf("Client disconnected.\n");
}


/* =========================================
   IP EN POORT OPVRAGEN
   ========================================= */

void get_client_address(const Client *client,
                        char *ip,
                        size_t ip_size,
                        char *port,
                        size_t port_size)
{
    int error = getnameinfo(
        (const struct sockaddr *)&client->address,
        client->address_length,
        ip,
        (socklen_t)ip_size,
        port,
        (socklen_t)port_size,
        NI_NUMERICHOST | NI_NUMERICSERV
    );

    if (error != 0)
    {
        snprintf(ip, ip_size, "Unknown");
        snprintf(port, port_size, "Unknown");
    }
}


/* =========================================
   HIGH-SCORE TOEVOEGEN
   ========================================= */

void add_highscore(HighScore scores[],
                   const Client *client)
{
    HighScore new_score;

    memset(&new_score, 0, sizeof(new_score));

    get_client_address(
        client,
        new_score.ip,
        sizeof(new_score.ip),
        new_score.port,
        sizeof(new_score.port)
    );

    new_score.attempts = client->attempts;

    int position = MAX_HIGHSCORES;

    for (int i = 0; i < MAX_HIGHSCORES; i++)
    {
        if (scores[i].attempts == 0 ||
            new_score.attempts < scores[i].attempts)
        {
            position = i;
            break;
        }
    }

    if (position == MAX_HIGHSCORES)
        return;

    for (int i = MAX_HIGHSCORES - 1;
         i > position;
         i--)
    {
        scores[i] = scores[i - 1];
    }

    scores[position] = new_score;
}


/* =========================================
   HIGH-SCORE WEERGEVEN
   ========================================= */

void print_highscores(const HighScore scores[])
{
    printf("\n========== HIGH-SCORE ==========\n");

    printf("%-5s %-20s %-10s %-10s\n",
           "Rank",
           "IP",
           "Port",
           "Pogingen");

    for (int i = 0; i < MAX_HIGHSCORES; i++)
    {
        if (scores[i].attempts == 0)
            continue;

        printf("%-5d %-20s %-10s %-10" PRIu32 "\n",
               i + 1,
               scores[i].ip,
               scores[i].port,
               scores[i].attempts);
    }

    printf("================================\n");
}


/* =========================================
   GOK VERWERKEN
   ========================================= */

int process_guess(Client *client,
                  HighScore scores[],
                  const GameConfig *config)
{
    char *input = client->input;

    input[client->input_length] = '\0';

    printf("Received guess: %s\n", input);

    if (strcmp(input, "STOP") == 0)
    {
        printf("STOP received!\n");
        return 0;
    }

    errno = 0;

    char *endptr;

    long value = strtol(input, &endptr, 10);

    if (errno == ERANGE ||
        endptr == input ||
        *endptr != '\0' ||
        value < INT32_MIN ||
        value > INT32_MAX)
    {
        printf("Invalid guess: %s\n", input);
        return 1;
    }

    int32_t guess = (int32_t)value;

    client->attempts++;

    int32_t response;

    if (guess < client->secret_number)
    {
        response = 1;
        printf("Hoger!\n");
    }
    else if (guess > client->secret_number)
    {
        response = -1;
        printf("Lager!\n");
    }
    else
    {
        response = 0;

        printf("Correct! Client heeft gewonnen!\n");

        add_highscore(scores, client);

        print_highscores(scores);

        client->secret_number =
            generate_random_number(config);

        client->attempts = 0;

        printf("Nieuw spel gestart voor deze client.\n");
    }

    char message[16];

    int length = snprintf(
        message,
        sizeof(message),
        "%" PRId32 "\r\n",
        response
    );

    if (length < 0 ||
        send_all(
            client->socket,
            message,
            (size_t)length
        ) < 0)
    {
        return 0;
    }

    return 1;
}


/* =========================================
   ONTVANGEN DATA VERWERKEN
   ========================================= */

int process_received_data(Client *client,
                          const char *data,
                          int length,
                          HighScore scores[],
                          const GameConfig *config)
{
    for (int i = 0; i < length; i++)
    {
        char c = data[i];

        /*
           CRLF: de LF na een CR overslaan.
        */

        if (client->skip_lf)
        {
            client->skip_lf = 0;

            if (c == '\n')
                continue;
        }

        /*
           Zowel CR als LF is een regeleinde.
        */

        if (c == '\r' || c == '\n')
        {
            if (c == '\r')
                client->skip_lf = 1;

            if (client->overflow)
            {
                printf("Input too long. Ignored.\n");

                client->overflow = 0;
                client->input_length = 0;

                continue;
            }

            if (client->input_length == 0)
                continue;

            int result = process_guess(
                client,
                scores,
                config
            );

            client->input_length = 0;

            if (result == 0)
                return 0;
        }
        else
        {
            if (client->overflow)
                continue;

            if (client->input_length >= INPUT_SIZE - 1)
            {
                client->overflow = 1;
                continue;
            }

            client->input[client->input_length++] = c;
        }
    }

    return 1;
}


/* =========================================
   SELECT SERVER
   ========================================= */

void execution(socket_t server_socket,
               Client clients[],
               HighScore scores[],
               const GameConfig *config)
{
    fd_set readfds;

    while (1)
    {
        FD_ZERO(&readfds);

        FD_SET(server_socket, &readfds);

#ifndef _WIN32
        socket_t max_socket = server_socket;
#endif

        /*
           Alle actieve clients toevoegen
           aan de read file descriptor set.
        */

        for (int i = 0; i < MAX_CLIENTS; i++)
        {
            if (!clients[i].active)
                continue;

            FD_SET(clients[i].socket, &readfds);

#ifndef _WIN32
            if (clients[i].socket > max_socket)
                max_socket = clients[i].socket;
#endif
        }

        printf("\nWachten op activiteit...\n");

        /*
           Wachten tot een socket klaar is
           om gelezen te worden.
        */

        int activity = select(
#ifdef _WIN32
            0,
#else
            max_socket + 1,
#endif
            &readfds,
            NULL,
            NULL,
            NULL
        );

        if (activity == SOCKET_ERROR)
        {
            report_socket_error("select");
            break;
        }

        /*
           Nieuwe client controleren.
        */

        if (FD_ISSET(server_socket, &readfds))
        {
            add_client(
                server_socket,
                clients,
                config
            );
        }

        /*
           Bestaande clients controleren.
        */

        for (int i = 0; i < MAX_CLIENTS; i++)
        {
            Client *client = &clients[i];

            if (!client->active)
                continue;

            if (!FD_ISSET(client->socket, &readfds))
                continue;

            char buffer[512];

            int received = recv(
                client->socket,
                buffer,
                sizeof(buffer),
                0
            );

            if (received <= 0)
            {
                if (received < 0)
                    report_socket_error("recv");

                remove_client(client);
                continue;
            }

            printf(
                "Data ontvangen van client %d: %d bytes\n",
                i,
                received
            );

            int result = process_received_data(
                client,
                buffer,
                received,
                scores,
                config
            );

            if (result == 0)
            {
                remove_client(client);
            }
        }
    }
}


/* =========================================
   CLEANUP
   ========================================= */

void cleanup(socket_t server_socket,
             Client clients[])
{
    for (int i = 0; i < MAX_CLIENTS; i++)
    {
        if (clients[i].active)
            remove_client(&clients[i]);
    }

    if (server_socket != INVALID_SOCKET_VALUE)
        CLOSE_SOCKET(server_socket);

    printf("\nServer closed.\n");
}


/* =========================================
   MAIN
   ========================================= */

int main(void)
{
    socket_t server_socket;

    Client clients[MAX_CLIENTS] = {0};

    HighScore scores[MAX_HIGHSCORES] = {0};

    GameConfig config;

    OSInit();

    srand((unsigned int)time(NULL));

    printf("=================================\n");
    printf("       MULTI-CLIENT SERVER\n");
    printf("=================================\n");

    printf("Geef het minimum getal: ");

    if (scanf("%" SCNd32, &config.min_number) != 1)
    {
        printf("Ongeldige invoer.\n");
        OSCleanup();
        return EXIT_FAILURE;
    }

    printf("Geef het maximum getal: ");

    if (scanf("%" SCNd32, &config.max_number) != 1 ||
        config.min_number >= config.max_number)
    {
        printf("Ongeldige minimum- of maximumwaarde.\n");
        OSCleanup();
        return EXIT_FAILURE;
    }

    /*
       Resterende invoer van scanf verwijderen.
    */

    int ch;

    while ((ch = getchar()) != '\n' && ch != EOF)
    {
    }

    server_socket = initialization();

    if (server_socket == INVALID_SOCKET_VALUE)
    {
        OSCleanup();
        return EXIT_FAILURE;
    }

    execution(
        server_socket,
        clients,
        scores,
        &config
    );

    cleanup(server_socket, clients);

    OSCleanup();

    return EXIT_SUCCESS;
}