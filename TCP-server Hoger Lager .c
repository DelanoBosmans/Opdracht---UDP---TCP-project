#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <inttypes.h>
#include <string.h>
#include <time.h>
#include <limits.h>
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

void OSInit(void)
{
    WSADATA wsaData;
    int error = WSAStartup(MAKEWORD(2, 2), &wsaData);

    if (error != 0)
    {
        fprintf(stderr, "WSAStartup error: %d\n", error);
        exit(EXIT_FAILURE);
    }
}

void OSCleanup(void)
{
    WSACleanup();
}

void report_socket_error(const char *message)
{
    fprintf(stderr, "%s: WSA error = %d\n",
            message, WSAGetLastError());
}

#else

#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>

typedef int socket_t;

#define CLOSE_SOCKET close
#define INVALID_SOCKET_VALUE (-1)

void OSInit(void)
{
    signal(SIGPIPE, SIG_IGN);
}

void OSCleanup(void)
{
}

void report_socket_error(const char *message)
{
    perror(message);
}

#endif

#define PORT "24042"

int32_t min_number;
int32_t max_number;
int32_t random_number;


int send_all(socket_t client_socket,
             const char *data,
             size_t length)
{
    size_t total = 0;

    while (total < length)
    {
        int sent = send(client_socket,
                        data + total,
                        (int)(length - total),
                        0);

        if (sent <= 0)
        {
            report_socket_error("send");
            return -1;
        }

        total += sent;
    }

    return 0;
}


/* Ontvang een ASCII-getal */
int receive_guess(socket_t client_socket, int32_t *guess)
{
    char buffer[32];
    int i = 0;
    char c;

    while (i < (int)sizeof(buffer) - 1)
    {
        int received = recv(client_socket, &c, 1, 0);

        if (received <= 0)
        {
            if (received == 0)
                printf("Client disconnected.\n");
            else
                report_socket_error("recv");

            return 0;
        }

        if ((c == '\r' || c == '\n') && i == 0)
            continue;

        if (c == '\r' || c == '\n')
            break;

        buffer[i++] = c;
    }

    buffer[i] = '\0';

    if (i == 0)
        return -1;

    char *endptr;
    long value = strtol(buffer, &endptr, 10);

    if (endptr == buffer ||
        *endptr != '\0' ||
        value < INT32_MIN ||
        value > INT32_MAX)
    {
        printf("Invalid guess: %s\n", buffer);
        return -1;
    }

    *guess = (int32_t)value;

    printf("Received guess: %" PRId32 "\n", *guess);

    return 1;
}


/* Genereer een nieuw geheim getal */
void generate_random_number(void)
{
    int64_t range = (int64_t)max_number -
                    (int64_t)min_number + 1;

    random_number = min_number +
                    (int32_t)((uint64_t)rand() % range);

    printf("\nNieuw geheim getal gegenereerd!\n");
}


/* Start de server */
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

    int error = getaddrinfo(NULL, PORT, &hints, &result);

    if (error != 0)
    {
        fprintf(stderr, "getaddrinfo failed: %d\n", error);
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

        if (bind(server_socket,
                 iterator->ai_addr,
                 (int)iterator->ai_addrlen) == 0)
            break;

        CLOSE_SOCKET(server_socket);
        server_socket = INVALID_SOCKET_VALUE;
    }

    freeaddrinfo(result);

    if (server_socket == INVALID_SOCKET_VALUE)
    {
        report_socket_error("bind");
        return INVALID_SOCKET_VALUE;
    }

    if (listen(server_socket, 1) == SOCKET_ERROR)
    {
        report_socket_error("listen");
        CLOSE_SOCKET(server_socket);
        return INVALID_SOCKET_VALUE;
    }

    printf("Server listening on port %s...\n", PORT);

    return server_socket;
}


/* Wacht op een client */
socket_t connection(socket_t server_socket)
{
    socket_t client_socket = accept(
        server_socket,
        NULL,
        NULL
    );

    if (client_socket == INVALID_SOCKET_VALUE)
    {
        report_socket_error("accept");
        return INVALID_SOCKET_VALUE;
    }

    printf("Client connected!\n");

    return client_socket;
}


/* Speel het spel */
void execution(socket_t client_socket)
{
    while (1)
    {
        int32_t guess;

        printf("\nWachten op een gok...\n");

        int status = receive_guess(client_socket, &guess);

        if (status == 0)
            break;

        if (status < 0)
            continue;

        int32_t response;

        if (guess < random_number)
        {
            response = 1;
            printf("Hoger!\n");
        }
        else if (guess > random_number)
        {
            response = -1;
            printf("Lager!\n");
        }
        else
        {
            response = 0;
            printf("Correct! Je hebt het getal geraden!\n");
        }

        char message[16];

        int length = snprintf(
            message,
            sizeof(message),
            "%" PRId32 "\r\n",
            response
        );

        if (send_all(client_socket, message, (size_t)length) < 0)
            break;

        if (response == 0)
        {
            char answer[16];

            printf("\nWil je opnieuw spelen? (j/n): ");

            if (fgets(answer, sizeof(answer), stdin) == NULL)
                break;

            if (answer[0] == 'j' || answer[0] == 'J')
            {
                generate_random_number();
                printf("Nieuw spel gestart!\n");
            }
            else
            {
                printf("Bedankt voor het spelen!\n");
                break;
            }
        }
    }
}


/* Sluit sockets */
void cleanup(socket_t client_socket, socket_t server_socket)
{
    if (client_socket != INVALID_SOCKET_VALUE)
        CLOSE_SOCKET(client_socket);

    if (server_socket != INVALID_SOCKET_VALUE)
        CLOSE_SOCKET(server_socket);

    printf("Server closed.\n");
}


/* Hoofdprogramma */
int main(void)
{
    socket_t server_socket;
    socket_t client_socket = INVALID_SOCKET_VALUE;

    OSInit();
    srand((unsigned int)time(NULL));

    printf("=================================\n");
    printf("           START!\n");
    printf("=================================\n");

    printf("Geef het minimum getal: ");

    if (scanf("%" SCNd32, &min_number) != 1)
    {
        printf("Ongeldige invoer.\n");
        OSCleanup();
        return EXIT_FAILURE;
    }

    printf("Geef het maximum getal: ");

    if (scanf("%" SCNd32, &max_number) != 1 ||
        min_number >= max_number)
    {
        printf("Ongeldige minimum- of maximumwaarde.\n");
        OSCleanup();
        return EXIT_FAILURE;
    }

    /* Verwijder de resterende newline van scanf */
    int ch;
    while ((ch = getchar()) != '\n' && ch != EOF)
    {
    }

    generate_random_number();

    server_socket = initialization();

    if (server_socket == INVALID_SOCKET_VALUE)
    {
        OSCleanup();
        return EXIT_FAILURE;
    }

    client_socket = connection(server_socket);

    if (client_socket != INVALID_SOCKET_VALUE)
        execution(client_socket);

    cleanup(client_socket, server_socket);

    OSCleanup();

    return EXIT_SUCCESS;
}