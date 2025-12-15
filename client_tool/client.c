#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <arpa/inet.h>

#define SERVER_HOST 		"127.0.0.1"
#define SERVER_PORT 		9000
#define MAX_RESPONSE_SIZE 	4096 
#define MAX_COMMAND_SIZE 	512


void usage(const char *progname) {
    fprintf(stderr, "Usage:\n");
    fprintf(stderr, "  %s GET <key>\n", progname);
    fprintf(stderr, "  %s PUT <key> <value>\n", progname);
    fprintf(stderr, "  %s DELETE <key>\n", progname);
    fprintf(stderr, "\nExample: %s PUT user_id_10 \"Hello World\"\n", progname);
}

// Handles connection, sending the command, and receiving the response
int send_and_receive(const char *command) {
    int client_fd;
    struct sockaddr_in addr;
    char response[MAX_RESPONSE_SIZE];
    ssize_t bytes_received;

    if ((client_fd = socket(AF_INET, SOCK_STREAM, 0)) == -1) {
        perror("socket error");
        return -1;
    }

    // 2. Setup Address
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(SERVER_PORT);

    int pton_result = inet_pton(AF_INET, SERVER_HOST, &addr.sin_addr);

    if (pton_result <= 0) {
        if (pton_result == 0) {
            fprintf(stderr, "Error: Invalid IP address format for host '%s'.\n", SERVER_HOST);
        } else {
            perror("inet_pton system error");
        }
        return -1;
    }
    
    // 3. Connect to Daemon
    if (connect(client_fd, (struct sockaddr*)&addr, sizeof(addr)) == -1) {
        fprintf(stderr, "Error: Could not connect to daemon. Is the daemon running?\n");
        close(client_fd);
        return -1;
    }

    // 4. Send Command
    size_t cmd_len = strlen(command);
    if (write(client_fd, command, cmd_len) != (ssize_t)cmd_len) {
        perror("write error");
        close(client_fd);
        return -1;
    }
    
    // Commands often need a newline terminator for the server parser
    if (write(client_fd, "\n", 1) != 1) {
        perror("write newline error");
        close(client_fd);
        return -1;
    }

    // 5. Receive response and read it
    bytes_received = read(client_fd, response, sizeof(response) - 1);
    
    if (bytes_received > 0) {
        response[bytes_received] = '\0'; // Null-terminate the response

        // Remove trailing newline if present for clean output
        if (bytes_received > 0 && response[bytes_received - 1] == '\n') {
            response[bytes_received - 1] = '\0';
        }
        printf("%s\n", response);
    } else if (bytes_received == 0) {
        fprintf(stderr, "Connection closed by server without response.\n");
    } else {
        perror("read error");
    }

    close(client_fd);
    return 0;
}

int main(int argc, char *argv[]) {
    char command[MAX_COMMAND_SIZE];
    
    if (argc < 3) {
        usage(argv[0]);
        return 1;
    }

    if (strcmp(argv[1], "GET") == 0 || strcmp(argv[1], "DELETE") == 0) {
      	if (argc != 3) {
            usage(argv[0]);
            return 1;
        }
        snprintf(command, sizeof(command), "%s %s", argv[1], argv[2]);
        
    } else if (strcmp(argv[1], "PUT") == 0) {
        if (argc < 4) {
            usage(argv[0]);
            return 1;
        }
        char *value_start = argv[3];
        snprintf(command, sizeof(command), "%s %s %s", argv[1], argv[2], value_start);

    } else {
        usage(argv[0]);
        return 1;
    }

    // Execute the command via socket
    return send_and_receive(command);
}
