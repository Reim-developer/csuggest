#ifndef CSUGGEST_ERROR_H
#define CSUGGEST_ERROR_H

#include <csuggest/types.h>

/* Return a static string describing `err`. The string is owned by the
 * library and must not be modified or freed. */
const char *csuggest_strerror(int err);

#endif /* CSUGGEST_ERROR_H */
