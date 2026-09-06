#include "stam.hh"

#include "doctest.h"
#include <sqlwriter.hh>

TEST_CASE("stam") {
  // Strikt genomen zijn deze tests afhankelijk van de inhoud van het woordenboek: als een nieuw enkelvoud van een
  // bepaald woord wordt uitgevonden en opgenomen in het woordenboek dan kunnen deze tests gaan falen.
  installDutchTokenizer(STAM_DEFAULT_AFF, STAM_DEFAULT_DIC);

  SQLiteWriter test(":memory:");

  test.query(R"(create virtual table bomen using fts5(naam, tokenize="dutch unicode61 tokenchars '_'"))");
  test.query(R"(create virtual table vocab using fts5vocab(bomen, row))");

  auto insert = [&](std::string s) { test.query("insert into bomen values (?)", {s}); };
  auto check = [&]() { return test.query("select term from vocab order by term"); };
  auto match = [&](std::string s) { return !test.query("select * from bomen where naam match ?", {s}).empty(); };

  SUBCASE("single unknown word is included as-is") {
    insert("goudlariks");

    auto res = check();
    CHECK_EQ(1, res.size());
    CHECK_EQ("goudlariks", res.at(0).at("term"));
  }

  SUBCASE("stem-invariant words are tokenized as usual") {
    insert("beuk xnopyt den gele_zeepboom");

    auto res = check();
    CHECK_EQ(4, res.size());
    CHECK_EQ("beuk", res.at(0).at("term"));
    CHECK_EQ("den", res.at(1).at("term"));
    CHECK_EQ("gele_zeepboom", res.at(2).at("term"));
    CHECK_EQ("xnopyt", res.at(3).at("term"));
  }

  SUBCASE("to-be-stemmed words are stemmed") {
    insert("cipressen en platanen");

    auto res = check();
    CHECK_EQ(3, res.size());
    CHECK_EQ("cipres", res.at(0).at("term"));
    CHECK_EQ("en", res.at(1).at("term"));
    CHECK_EQ("plataan", res.at(2).at("term"));
  }

  SUBCASE("to-be-stemmed document matches both already-stemmed and to-be-stemmed query") {
    insert("goudenregens");

    CHECK(match("goudenregen"));
    CHECK(match("goudenregens"));
  }

  SUBCASE("stemmed document matches both already-stemmed and to-be-stemmed query") {
    insert("walnotenboom");

    CHECK(match("walnotenboom"));
    CHECK(match("walnotenbomen"));
  }

  SUBCASE("stemmed document matches multiple potential forms") {
    insert("groente");

    CHECK(match("groente"));
    CHECK(match("groenten"));
    CHECK(match("groentes"));
    CHECK(match("groente AND groenten AND groentes"));
    CHECK(match("gro*"));
    CHECK(!match("groente AND groenten AND groentes AND fruit"));
  }
}