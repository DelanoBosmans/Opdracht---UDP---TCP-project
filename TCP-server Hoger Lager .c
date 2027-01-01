#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <inttypes.h>
#include <time.h>

#ifdef _WIN32

    #ifndef _WIN32_WINNT
        #define _WIN32_WINNT 0x0601
    #endif

    #include <winsock2.h>
    #include <ws2tcpip.h>

    typedef SOCKET socket_t;

    #define INVALID_SOCKET_VALUE INVALID_SOCKET
    #define SOCKET_ERROR_VALUE SOCKET_ERROR
    #define CLOSE_SOCKET closesocket
    #define SHUTDOWN_BOTH SD_BOTH

    void OSInit(void)
    {
        WSADATA wsaData;

        int WSAError = WSAStartup(MAKEWORD(2, 2), &wsaData);

        if (WSAError != 0)
        {
            fprintf(stderr, "WSAStartup error = %d\n", WSAError);
            exit(EXIT_FAILURE);
        }
    }

    void OSCleanup(void)
    {
        WSACleanup();
    }

#else

    #include <sys/socket.h>
    #include <sys/types.h>
    #include <netdb.h>
    #include <netinet/in.h>
    #include <arpa/inet.h>
    #include <unistd.h>

    typedef int socket_t;

    #define INVALID_SOCKET_VALUE (-1)
    #define SOCKET_ERROR_VALUE (-1)
    #define CLOSE_SOCKET close
    #define SHUTDOWN_BOTH SHUT_RDWR

    void OSInit(void) {}
    void OSCleanup(void) {}

#endif


// Constants
#define PORT "24042"


// Game variables
int32_t min_number = 0;
int32_t max_number = 0;
int32_t random_number = 0;


// Function declarations
socket_t initialization(void);
socket_t connection(socket_t internet_socket);

void execution(socket_t client_socket);

void cleanup(
    socket_t internet_socket,
    socket_t client_socket
);

int receive_all(socket_t socket, void *buffer, size_t length);
int send_all(socket_t socket, const void *buffer, size_t length);

void report_socket_error(const char *message);

int32_t generate_random_number(int32_t minimum, int32_t maximum);


// Main
int main(void)
{
    // Initialization
    OSInit();

    srand((unsigned int)time(NULL));

    // Ask for game settings
    printf("=================================\n");
    printf("          HOGER/LAGER\n");
    printf("=================================\n\n");

    printf("Geef het minimum getal: ");

    if (scanf("%" SCNd32, &min_number) != 1)
    {
        fprintf(stderr, "Ongeldige invoer.\n");
        OSCleanup();
        return EXIT_FAILURE;
    }

    printf("Geef het maximum getal: ");

    if (scanf("%" SCNd32, &max_number) != 1)
    {
        fprintf(stderr, "Ongeldige invoer.\n");
        OSCleanup();
        return EXIT_FAILURE;
    }

    if (min_number >= max_number)
    {
        fprintf(stderr, "Minimum moet kleiner zijn dan maximum.\n");
        OSCleanup();
        return EXIT_FAILURE;
    }

    // Create server
    socket_t internet_socket = initialization();

    // Accept client connection
    socket_t client_socket = connection(internet_socket);

    // Execute game
    execution(client_socket);

    // Cleanup
    cleanup(internet_socket, client_socket);

    OSCleanup();

    return EXIT_SUCCESS;
}


// Initialize TCP server
socket_t initialization(void)
{
    struct addrinfo internet_address_setup;
    struct addrinfo *internet_address_result;

    memset(&internet_address_setup, 0, sizeof internet_address_setup);

    internet_address_setup.ai_family = AF_INET;
    internet_address_setup.ai_socktype = SOCK_STREAM;
    internet_address_setup.ai_flags = AI_PASSIVE;

    int getaddrinfo_return = getaddrinfo(
        NULL,
        PORT,
        &internet_address_setup,
        &internet_address_result
    );

    if (getaddrinfo_return != 0)
    {
        fprintf(stderr, "getaddrinfo error: %d\n", getaddrinfo_return);
        exit(EXIT_FAILURE);
    }

    socket_t internet_socket = INVALID_SOCKET_VALUE;

    struct addrinfo *iterator = internet_address_result;

    while (iterator != NULL)
    {
        // Create socket
        internet_socket = socket(
            iterator->ai_family,
            iterator->ai_socktype,
            iterator->ai_protocol
        );

        if (internet_socket == INVALID_SOCKET_VALUE)
        {
            report_socket_error("socket");
        }
        else
        {
            // Allow address reuse
            int reuse = 1;

            if (setsockopt(
                internet_socket,
                SOL_SOCKET,
                SO_REUSEADDR,
                (const char *)&reuse,
                sizeof(reuse)
            ) == SOCKET_ERROR_VALUE)
            {
                report_socket_error("setsockopt");
            }

            // Bind socket
            int bind_return = bind(
                internet_socket,
                iterator->ai_addr,
                (int)iterator->ai_addrlen
            );

            if (bind_return == SOCKET_ERROR_VALUE)
            {
                report_socket_error("bind");

                CLOSE_SOCKET(internet_socket);
                internet_socket = INVALID_SOCKET_VALUE;
            }
            else
            {
                // Listen for connections
                int listen_return = listen(internet_socket, 1);

                if (listen_return == SOCKET_ERROR_VALUE)
                {
                    report_socket_error("listen");

                    CLOSE_SOCKET(internet_socket);
                    internet_socket = INVALID_SOCKET_VALUE;
                }
                else
                {
                    break;
                }
            }
        }

        iterator = iterator->ai_next;
    }

    freeaddrinfo(internet_address_result);

    if (internet_socket == INVALID_SOCKET_VALUE)
    {
        fprintf(stderr, "No valid socket address found.\n");
        exit(EXIT_FAILURE);
    }

    printf("\nServer is listening on port %s...\n", PORT);

    return internet_socket;
}


// Accept client connection
socket_t connection(socket_t internet_socket)
{
    struct sockaddr_storage client_internet_address;

#ifdef _WIN32
    int client_internet_address_length =
        sizeof client_internet_address;
#else
    socklen_t client_internet_address_length =
        sizeof client_internet_address;
#endif

    socket_t client_socket = accept(
        internet_socket,
        (struct sockaddr *)&client_internet_address,
        &client_internet_address_length
    );

    if (client_socket == INVALID_SOCKET_VALUE)
    {
        report_socket_error("accept");

        CLOSE_SOCKET(internet_socket);

        exit(EXIT_FAILURE);
    }

    printf("Client connected!\n");

    return client_socket;
}


// Receive all bytes
int receive_all(socket_t socket, void *buffer, size_t length)
{
    size_t total_received = 0;

    while (total_received < length)
    {
        int received = recv(
            socket,
            (char *)buffer + total_received,
            (int)(length - total_received),
            0
        );

        if (received == 0)
        {
            if (total_received == 0)
            {
                return 0;
            }

            fprintf(
                stderr,
                "Client disconnected before sending all 4 bytes.\n"
            );

            return -1;
        }

        if (received == SOCKET_ERROR_VALUE)
        {
            report_socket_error("recv");
            return -1;
        }

        total_received += (size_t)received;
    }

    return 1;
}


// Send all bytes
int send_all(socket_t socket, const void *buffer, size_t length)
{
    size_t total_sent = 0;

    while (total_sent < length)
    {
        int sent = send(
            socket,
            (const char *)buffer + total_sent,
            (int)(length - total_sent),
            0
        );

        if (sent == SOCKET_ERROR_VALUE)
        {
            report_socket_error("send");
            return -1;
        }

        if (sent == 0)
        {
            return -1;
        }

        total_sent += (size_t)sent;
    }

    return 1;
}


// Generate random number
int32_t generate_random_number(int32_t minimum, int32_t maximum)
{
    uint64_t range =
        (uint64_t)((int64_t)maximum - minimum) + 1;

    uint64_t base = (uint64_t)RAND_MAX + 1;
    uint64_t value;
    uint64_t space;
    uint64_t limit;

    do
    {
        value = 0;
        space = 1;

        while (space < range)
        {
            value = value * base + (unsigned int)rand();
            space *= base;
        }

        limit = space - (space % range);

    } while (value >= limit);

    return (int32_t)((int64_t)minimum + (value % range));
}


// Game execution
void execution(socket_t client_socket)
{
    // Generate secret number
    random_number = generate_random_number(
        min_number,
        max_number
    );

    printf("\n=================================\n");
    printf("           START!\n");
    printf("=================================\n");

    while (1)
    {
        // Receive integer from client
        uint32_t network_guess;
        uint32_t host_guess;

        int number_of_bytes_received = receive_all(
            client_socket,
            &network_guess,
            sizeof(network_guess)
        );

        if (number_of_bytes_received == 0)
        {
            printf("Client disconnected.\n");
            break;
        }

        if (number_of_bytes_received == -1)
        {
            break;
        }

        // Convert network-byte-order
        host_guess = ntohl(network_guess);

        int32_t guess;
        memcpy(&guess, &host_guess, sizeof(guess));

        printf("Received guess: %" PRId32 "\n", guess);

        // Compare guess
        int32_t result;

        if (guess < random_number)
        {
            printf("Hoger!\n");
            result = 1;
        }
        else if (guess > random_number)
        {
            printf("Lager!\n");
            result = -1;
        }
        else
        {
            printf(
                "Correct! The number was %" PRId32 "\n",
                random_number
            );

            result = 0;
        }

        // Send result to client
        uint32_t host_result = (uint32_t)result;
        uint32_t network_result = htonl(host_result);

        int number_of_bytes_sent = send_all(
            client_socket,
            &network_result,
            sizeof(network_result)
        );

        if (number_of_bytes_sent == -1)
        {
            break;
        }

        // Stop game if guess is correct
        if (result == 0)
        {
            break;
        }
    }
}


// Cleanup
void cleanup(
    socket_t internet_socket,
    socket_t client_socket
)
{
    int shutdown_return = shutdown(
        client_socket,
        SHUTDOWN_BOTH
    );

    if (shutdown_return == SOCKET_ERROR_VALUE)
    {
        report_socket_error("shutdown");
    }

    CLOSE_SOCKET(client_socket);
    CLOSE_SOCKET(internet_socket);

    printf("Server closed.\n");
}


// Report socket errors
void report_socket_error(const char *message)
{
#ifdef _WIN32

    fprintf(
        stderr,
        "%s: WSA error = %d\n",
        message,
        WSAGetLastError()
    );

#else

    perror(message);

#endif
}