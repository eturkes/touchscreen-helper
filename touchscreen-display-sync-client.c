#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#define CONTROL_SOCKET "/run/touchscreen-display-sync.sock"
#define RESPONSE_LIMIT 512
#define SOCKET_TIMEOUT_SECONDS 3

static int
report_system_error (const char *operation)
{
  fprintf (stderr,
           "touchscreen-display-sync-client: %s: %s\n",
           operation,
           strerror (errno));
  return 1;
}

static int
write_all (int          fd,
           const char  *buffer,
           size_t       length)
{
  size_t written = 0;

  while (written < length)
    {
      ssize_t result = write (fd, buffer + written, length - written);

      if (result > 0)
        {
          written += (size_t) result;
          continue;
        }
      if (result < 0 && errno == EINTR)
        continue;
      return report_system_error ("could not write to helper socket");
    }

  return 0;
}

int
main (int   argc,
      char *argv[])
{
  struct sockaddr_un address = { 0 };
  struct timeval timeout = { SOCKET_TIMEOUT_SECONDS, 0 };
  char payload[16];
  char response[RESPONSE_LIMIT + 1];
  char *start;
  size_t used = 0;
  socklen_t address_length;
  int fd;
  int payload_length;

  if (argc != 2 ||
      (strcmp (argv[1], "sync") != 0 && strcmp (argv[1], "enable") != 0))
    {
      fprintf (stderr, "Usage: %s {sync|enable}\n", argv[0]);
      return 2;
    }

  signal (SIGPIPE, SIG_IGN);
  payload_length = snprintf (payload, sizeof payload, "%s\n", argv[1]);
  if (payload_length < 0 || (size_t) payload_length >= sizeof payload)
    {
      fprintf (stderr, "touchscreen-display-sync-client: invalid request\n");
      return 2;
    }

  if (strlen (CONTROL_SOCKET) >= sizeof address.sun_path)
    {
      fprintf (stderr,
               "touchscreen-display-sync-client: socket path is too long\n");
      return 1;
    }

  fd = socket (AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0)
    return report_system_error ("could not create helper socket");

  (void) setsockopt (fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
  (void) setsockopt (fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);

  address.sun_family = AF_UNIX;
  memcpy (address.sun_path, CONTROL_SOCKET, strlen (CONTROL_SOCKET) + 1);
  address_length = (socklen_t) (offsetof (struct sockaddr_un, sun_path) +
                                strlen (address.sun_path) + 1);
  if (connect (fd, (struct sockaddr *) &address, address_length) < 0)
    {
      int result = report_system_error ("could not connect to helper socket");
      close (fd);
      return result;
    }

  if (write_all (fd, payload, (size_t) payload_length) != 0)
    {
      close (fd);
      return 1;
    }
  (void) shutdown (fd, SHUT_WR);

  while (used < RESPONSE_LIMIT)
    {
      ssize_t result = read (fd, response + used, RESPONSE_LIMIT - used);

      if (result > 0)
        {
          used += (size_t) result;
          continue;
        }
      if (result == 0)
        break;
      if (errno == EINTR)
        continue;

      result = report_system_error ("could not read helper response");
      close (fd);
      return (int) result;
    }
  close (fd);

  if (used == RESPONSE_LIMIT)
    {
      fprintf (stderr,
               "touchscreen-display-sync-client: helper response is too long\n");
      return 1;
    }

  response[used] = '\0';
  while (used > 0 && isspace ((unsigned char) response[used - 1]))
    response[--used] = '\0';
  start = response;
  while (*start != '\0' && isspace ((unsigned char) *start))
    start++;

  if (strncmp (start, "ok ", 3) != 0)
    {
      fprintf (stderr,
               "touchscreen-display-sync-client: %s\n",
               *start != '\0' ? start : "helper returned no response");
      return 1;
    }

  printf ("%s\n", start + 3);
  return 0;
}
