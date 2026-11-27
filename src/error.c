#include <csuggest/error.h>

const char *csuggest_strerror(int err) {
    switch (err) {
    case CSUGGEST_OK:
        return "success";
    case CSUGGEST_HELP:
        return "help requested";
    case CSUGGEST_ERR_UNKNOWN:
        return "unknown option or command";
    case CSUGGEST_ERR_MISSING:
        return "missing required option or value";
    case CSUGGEST_ERR_INVALID:
        return "invalid value";
    case CSUGGEST_ERR_NOSPACE:
        return "not enough space";
    case CSUGGEST_ERR_IO:
        return "I/O error";
    case CSUGGEST_ERR_NOHANDLER:
        return "no handler for command";
    default:
        return "unknown error";
    }
}
