#pragma once

// Logica voor het doen van 'stemming', woorden terugbrengen tot een grondvorm, tijdens indexeren en zoeken. Met deze
// stap worden bijvoorbeeld de woorden "vergadering" en "vergaderingen" gelijk geindexeerd en als zodanig vindbaar.
// Zie stamtest.cc voor gebruiksvoorbeelden.
//
// Niet gerelateerd aan stemmingen over moties in de Tweede Kamer, zie daarvoor o.a. stemming.html.

#ifndef STAM_DEFAULT_AFF
#define STAM_DEFAULT_AFF "/usr/share/hunspell/nl_NL.aff"
#endif

#ifndef STAM_DEFAULT_DIC
#define STAM_DEFAULT_DIC "/usr/share/hunspell/nl_NL.dic"
#endif

// Voeg de FTS5 wrapper tokenizer 'dutch' toe aan elke SQLite-databaseverbinding die vanaf nu wordt gemaakt.
int installDutchTokenizer(const char* affpath, const char *dicpath);