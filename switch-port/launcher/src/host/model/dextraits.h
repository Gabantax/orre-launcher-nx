/* Each Pokémon's Pokédex colour and body shape by National number (1-807), one letter each: 'a' + the value - 1
 * (DEX_COLOURS / DEX_SHAPES), index 0 unused. Facts from PokéAPI's pokemon_species.csv (color_id, shape_id), not from a
 * game. Written by launcher/dex-traits.js; do not edit.
 *
 * PokéAPI: Copyright (c) 2013-2023 Paul Hallett and PokéAPI contributors, BSD-3-Clause. Redistribution and use in source
 * and binary forms, with or without modification, are permitted provided that the conditions of that licence are met
 * (https://github.com/PokeAPI/pokeapi/blob/master/LICENSE.md). Pokémon and Pokémon character names are trademarks of
 * Nintendo. */
#ifndef DEXTRAITS_H
#define DEXTRAITS_H

enum { DEX_TRAITS_LAST = 807 };
static const char* const DEX_COLOURS[10] = {"Black", "Blue", "Brown", "Gray", "Green", "Pink", "Purple", "Red", "White", "Yellow"};
static const char* const DEX_SHAPES[14] = {"Head", "Serpent", "Fins", "Head and arms", "Head and base", "Bipedal, tailed", "Head and legs",
    "Quadruped", "One pair of wings", "Tentacles", "Multiple bodies", "Bipedal, tailless", "Two pairs of wings", "Insectoid"};
static const char DEX_COLOUR_OF[] =
    "-eeehhhbbbeeicjjcccgcccggjjjjbbbgggffcjffggbbhhhggccjjjbccccbbbcccdddeeebbcccjjffddccciigggggggdjjhh"
    "hhfjccccfggddfbcbbhhcgfehjhcchbbgcbjhfbbccgabjjbbcgfeeejjjbbbcccchhehgbbjffiieeifjebbcefebgjjhbbgaaf"
    "dabjdgjgdfgdhjbacchhccfdhhgdaabbdhcigcfjhffjcbedeiheeeehhhbbbddcihijgeeeecccbbijiiibbcecicdjcfbbjcbd"
    "fggadddbhejjjdgeeghbbbjhcagcceeeebbiajhdbhhcageddcfdeaaaaebibddbbbbbfdfbibbbbcbdhbbhejheeecccbbbcccc"
    "chhbbbeebbddeejjjiccfggggggccgaddjggeecffagbbbabbccggbbebbbiiadfdbjhieebgchidaihjfbigciajbbaeijeeehh"
    "hbbbcccddggeehhbbffdddaabbbbbddfddcbbbhbjejhdheeeeecchhhehhjhaajbbjjeeddddgggeeebiiiifcibdiiiifjjddd"
    "ddibbbciaaeejiibhhcjgheehhcihcchdbbbiibdeebiacdjigeeehhhbbbcchhhaaicciiicciiidbcccffiibbccccbbjjchbb"
    "fejdgggdccccbbggbhefgcccchhhbbbaaaccdebgihjjccbbbcceeffggaaffgggeiiddccaddcbhdjfiedddjfhgbbigihiaeia"
    "addggdij";
static const char DEX_SHAPE_OF[] =
    "-hhhffffffnbmnbmiiihhiibbhfffhhfhhfffhhlliigllnnlmekhhffffhhgllfflfllleejjdllhhhfdkiggccddaaadfbllnn"
    "aakgffllfakhffgfeecceelmlfflhcbcahhhhgjjnfiliiibbfffhhhlhhfffhhiiiinnmcchfllliihfflffllffffalmgfhhif"
    "aaehaabiblfcmnlfffbbhhncjiiihhehhghflfllfflhhhfbfiilfffgffhffhhhhnamamnllglliiiilllnmgfhflnmefffllgl"
    "hhllhhfllhhfffllddcccchhhdffnmilliifbaaccnnddeenfcbafafdlhdhflacchabbcclhhedkllliicfbllhhhffflffiiih"
    "flmhhhllffhheemkmhhhkgbbfddffaihhlhhadgllieffflffhhnnlljccifffdlflffimhhihdlkddafffhfhljbdllhhlffbhf"
    "fffhhfhhhhhffffffhliiihhgjjiiflflllcflllndlnanaleechhflhennffidehfiillhfhhlllaadiieekhhhldddjjcnnajk"
    "kkcccfleddffffhaadcfffllllhiiiifnhhfnmhhhddifdfhllfffhffhllffiiinemhhdddhhflhffekedlgljekkeenbffffhh"
    "hlfabbfadjaehhiihibddhiiihhfccciiihhnbnnninmhhcejhhgnflelhhhfgllalfjlbbbhhalffbcbehffddddaahijjlfllf"
    "dllfihll";

#endif
