#ifndef AOKU_COUNTRIES_H
#define AOKU_COUNTRIES_H

// the name lazer gives a country by its code, as FR, nullptr for one it
// does not know.
[[gnu::pure]] const char *country_name(const char *code);

#endif
