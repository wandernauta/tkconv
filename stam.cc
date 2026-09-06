#include "stam.hh"

#include <cstring>
#include <hunspell/hunspell.h>
#include <mutex>
#include <sqlite3.h>
#include <string>

// SQLite heeft een ingebouwde algoritmische stemmer ('porter') maar deze is bedoeld voor Engelse tekst en de resultaten
// zijn niet geweldig voor Nederlandse tekst. We gebruiken in plaats daarvan woordenboekgebaseerde stemming in Hunspell.
// Net als de ingebouwde Porter stemmer is dit een 'wrapper tokenizer': het daadwerkelijke tokenizen wordt gedelegeerd.
//
// Om niet meerdere kopieën van het woordenboek in geheugen te hoeven laden/houden gebruiken we één Hunspell-instantie,
// gedeeld onder mutex, met process lifetime. Hunspell is niet thread-safe.
//
// Zie https://sqlite.org/fts5.html#extending_fts5

static std::mutex hunspell_mtx;
static Hunhandle* hunspell;

typedef int (*tokenCb)(void* pCtx, int tflags, const char* pToken, int nToken, int iStart, int iEnd);

struct Dutch
{
  // voor aanroepen en opruimen gewrapte tokenizer
  Fts5Tokenizer* delegateInstance;
  fts5_tokenizer_v2 delegateVtable;

  // voor aanroepen oorspronkelijke callback door onze callback
  void* delegateCtx;
  tokenCb delegateTokenCb;
};

// Vouw een nieuwe 'dutch' tokenizer om de tokenizer geconfigureerd in de resterende argumenten.
static int dutchCreate(void* pApi, const char** azArg, int nArg, Fts5Tokenizer** ppOut)
{
  int ret = SQLITE_OK;
  std::lock_guard g(hunspell_mtx);

  fts5_api* fts5 = (fts5_api*)pApi;
  if (!fts5)
    return SQLITE_ERROR;
  if (nArg < 1)
    return SQLITE_MISUSE;

  void* userData = nullptr;
  fts5_tokenizer_v2* vtab = nullptr;
  if ((ret = fts5->xFindTokenizer_v2(fts5, azArg[0], &userData, &vtab)) != SQLITE_OK)
    return ret;

  Fts5Tokenizer* instance = nullptr;
  if ((ret = vtab->xCreate(userData, azArg + 1, nArg - 1, &instance)) != SQLITE_OK)
    return ret;

  Dutch* self = new Dutch;
  self->delegateInstance = instance;
  memcpy(&self->delegateVtable, vtab, sizeof(fts5_tokenizer_v2));
  self->delegateCtx = nullptr;
  self->delegateTokenCb = nullptr;
  *ppOut = (Fts5Tokenizer*)self;
  return ret;
}

static void dutchDelete(Fts5Tokenizer* p)
{
  std::lock_guard g(hunspell_mtx);
  Dutch* self = (Dutch*)p;
  self->delegateVtable.xDelete(self->delegateInstance);
  delete self;
}

// Stem een token en delegeer naar oorspronkelijke callback. Aangeroepen voor elk token. Mutex is locked.
static int dutchTokenCb(void* pCtx, int tflags, const char* pToken, int nToken, int iStart, int iEnd)
{
  Dutch* self = (Dutch*)pCtx;

  char** analysis = nullptr;
  char** stems = nullptr;
  int aSize = Hunspell_analyze(hunspell, &analysis, std::string(pToken, nToken).c_str());
  int sSize = Hunspell_stem2(hunspell, &stems, analysis, aSize);
  int rc = 0;

  if (sSize == 0)
  {
    // Komt niet voor in woordenboek, gedrag onveranderd.
    rc = self->delegateTokenCb(self->delegateCtx, tflags, pToken, nToken, iStart, iEnd);
  }
  else
  {
    // Eén of meerdere grondvormen gevonden, indexeer of zoek de grondvormen.
    for (int i = 0; i < sSize && rc == 0; i++)
    {
      rc = self->delegateTokenCb(self->delegateCtx, tflags, stems[i], (int)strlen(stems[i]), iStart, iEnd);
      tflags |= FTS5_TOKEN_COLOCATED;
    }
  }

  Hunspell_free_list(hunspell, &analysis, aSize);
  Hunspell_free_list(hunspell, &stems, sSize);
  return rc;
}

static int dutchTokenize(Fts5Tokenizer* p, void* pCtx, int flags, const char* pText, int nText, const char* pLocale,
                         int nLocale, tokenCb xToken)
{
  Dutch* self = (Dutch*)p;
  std::lock_guard g(hunspell_mtx);

  if (flags & FTS5_TOKENIZE_QUERY || flags & FTS5_TOKENIZE_DOCUMENT) {
    // stemmen alleen noodzakelijk aangeroepen voor document of query, stemmen noodzakelijk, niet voor snippets
    self->delegateCtx = pCtx;
    self->delegateTokenCb = xToken;
    pCtx = self;
    xToken = dutchTokenCb;
  }

  return self->delegateVtable.xTokenize(self->delegateInstance, pCtx, flags, pText, nText, pLocale, nLocale, xToken);
}

static int dutchTokenizer(sqlite3* db, char**, const sqlite3_api_routines*)
{
  int rc = SQLITE_OK;

  fts5_api* fts5 = nullptr;

  sqlite3_stmt* fts5stmt = nullptr;
  sqlite3_prepare(db, "select fts5(?)", -1, &fts5stmt, nullptr);
  sqlite3_bind_pointer(fts5stmt, 1, &fts5, "fts5_api_ptr", nullptr);
  sqlite3_step(fts5stmt);
  rc = sqlite3_finalize(fts5stmt);
  if (rc != SQLITE_OK)
    return rc;

  fts5_tokenizer_v2 dutch = {.iVersion = 2, .xCreate = dutchCreate, .xDelete = dutchDelete, .xTokenize = dutchTokenize};

  return fts5->xCreateTokenizer_v2(fts5, "dutch", fts5, &dutch, nullptr);
}

int installDutchTokenizer(const char* aff, const char* dic)
{
  std::lock_guard f(hunspell_mtx);

  if (hunspell == nullptr)
    hunspell = Hunspell_create(aff, dic);

  if (hunspell == nullptr)
    return SQLITE_ERROR;

  return sqlite3_auto_extension((void(*)())dutchTokenizer);
}
