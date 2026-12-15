#ifndef UPDATE_H
#define UPDATE_H

// Replaces the running etali with the latest GitHub release, if it is newer.
// Returns the process exit code.
int self_update();

// Windows: deletes the binary a previous update left behind (no-op elsewhere)
void remove_old_binary();

#endif
