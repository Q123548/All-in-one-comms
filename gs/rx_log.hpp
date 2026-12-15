#pragma once

// Keep receiver diagnostics off the payload stream.
#define IPC_MSG(...) fprintf(stderr, __VA_ARGS__)
#define IPC_MSG_SEND() fflush(stderr)
