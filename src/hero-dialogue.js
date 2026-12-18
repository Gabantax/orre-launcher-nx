'use strict';

// Only these US messages refer to the player in these words. Each edit is [disc, She, They].
// Keep the scope as narrow as possible: even a single speech can refer to two different people.
// The keys are hexadecimal, as in a language pack. Group them by disc archive to read each once.
const he = ['he', 'she', 'they'], hes = ["he's", "she's", "they're"], him = ['him', 'her', 'them'];
const his = ['his', 'her', 'their'], himself = ['himself', 'herself', 'themselves'];
const boy = ['boy', 'girl', 'kid'], lad = ['lad', 'lass', 'kid'], guy = ['guy', 'girl', 'kid'];
const man = ['man', 'woman', 'person'], friend = ['guy', 'friend', 'friend'];
const bigGuy = ['big guy', 'big gal', 'pal'], sonny = ['sonny', 'dear', 'kid'];
const stammer = ['L-lad', 'L-lass', 'K-kid'];
// Move the break with the longer wording so the first line still fits the dialogue box.
const quickDecision = ['man who can come to a quick\ndecision', 'woman who can come to a\nquick decision', 'person who can come to a\nquick decision'];
const brother = ['brother', 'sister', 'sibling'];
// A stranger addressing the player as "son" is different from their mother talking about her children.
const son = ['son', 'dear', 'kid'];
const pal = ['man', 'pal', 'pal'];

const colosseum = {
  m1_carde_1: { 0x3b85: [['Excuse me, sir', "Excuse me, ma'am", 'Excuse me']] },
  pda_menu: { 0x3ea8: [bigGuy], 0x3f08: [bigGuy], 0x3f0a: [bigGuy], 0x3f31: [bigGuy], 0x3f32: [bigGuy] },
  fight_common: {
    0x3f9d: [bigGuy], 0x4030: [man], 0x4032: [man], 0x4340: [boy], 0x4e4e: [lad], 0x527e: [boy],
    0x53cc: [he], 0x547e: [['He has', 'She has', 'They have']],
    0x57f7: [sonny], 0x58a6: [boy], 0x58c3: [sonny], 0x58ee: [['young man', 'young lady', 'young one']],
    0x593b: [pal], 0x59e5: [sonny],
  },
  s1_out: { 0x4349: [friend], 0x5688: [['guy', 'girl', 'one']] },
  m1_out: {
    0x42d6: [guy], 0x42dc: [['guy', 'girl', 'person']], 0x4e53: [hes, ['just like us', 'like us', 'like us']], 0x4e5d: [he],
    0x4eb4: [bigGuy], 0x4eb8: [bigGuy], 0x4f10: [['prince', 'princess', 'knight']], 0x5727: [bigGuy],
  },
  m1_housea_2f: { 0x4ea5: [guy] },
  m1_housea_1f: { 0x4f16: [him, ["He's the one that took", 'She took', 'They took']] },
  m1_pc_1f: { 0x4f1b: [bigGuy] },
  m2_out: {
    0x4f33: [boy], 0x506f: [quickDecision], 0x509e: [man], 0x50d0: [['Be a man', 'Be brave', 'Be brave']],
    0x5114: [pal], 0x5a28: [boy], 0x5b0e: [quickDecision], 0x5b2b: [man], 0x5b8a: [pal],
  },
  m2_building_1f: { 0x4fcd: [guy, him], 0x5062: [him], 0x5561: [guy, hes] },
  m2_windmill_1f: { 0x508d: [man] },
  // Only Rui's date. The speaker's own "boyfriend" is her Mightyena.
  m3_out: { 0x51f2: [man, ['your boyfriend', 'your girlfriend', 'your partner']] },
  m3_cave_1f_1: { 0x51fd: [boy] },
  d2_magma_3: { 0x52b7: [bigGuy] },
  d2_cloud_1: { 0x5285: [['big guy', 'big girl', 'big kid']], 0x53c6: [boy] },
  d2_cloud_2: { 0x52d8: [boy], 0x53b8: [friend] },
  d2_magma_1: { 0x52de: [['Guy', 'Hey', 'Hey']], 0x5326: [lad], 0x5328: [lad] },
  d2_magma_2: { 0x5311: [['young fellow', 'young lady', 'young one']], 0x5399: [boy], 0x53b2: [bigGuy], 0x53b4: [guy] },
  d2_cloud_3: { 0x5343: [his] },
  d2_valley_3: { 0x537c: [friend], 0x5404: [sonny] },
  d2_valley_1: { 0x53a5: [him], 0x53ce: [bigGuy] },
  d4_dome_8: { 0x547f: [['that darling\nboy and girl', 'those darling\ngirls', 'that darling\npair']] },
  d4_tower_2f: { 0x54ef: [boy] },
  m4_enter_1f: { 0x55e5: [['fellow', 'miss', 'friend']] },
  m4_out: { 0x560d: [guy], 0x561c: [guy] },
  m4_subway_b2_1: { 0x5623: [["What's this little boy and girl", 'What are these two girls', 'What are these two kids']] },
  m4_subway_b3: { 0x562d: [boy] },
  m4_housea_1f: { 0x5666: [boy] },
  s1_shop_1f: { 0x568e: [lad] },
  m2_cave_1f_2: { 0x5a4a: [boy], 0x5a50: [['little man', 'little lady', 'little one']] },
  m2_guild_1f_2: { 0x5ac5: [bigGuy], 0x5ac8: [bigGuy], 0x5b10: [bigGuy] },
  s2_building_2f_2: { 0x5bd1: [guy] },
  s2_building_1f_2: { 0x5bee: [boy] },
};

const xd = {
  fight_common: {
    0x565c: [['my boy', 'my girl', 'my friend']], 0x5713: [he], 0x584d: [boy], 0x5983: [guy],
    0x5a3d: [['He really is', 'She really is', 'They really are']], 0x5dfd: [sonny], 0x5fbf: [pal],
  },
  d1_out: { 0x7563: [brother], 0x75c5: [brother], 0x75d3: [['one of \nour brothers', 'our new\nsister', 'one of\nus']] },
  d1_labo_b1: { 0x7573: [boy], 0x75a8: [boy], 0x75ab: [boy], 0x75af: [boy], 0x75ba: [hes], 0x75bb: [boy] },
  d1_labo_b3: { 0x758b: [boy] },
  d3_ship_deck: { 0x7d0a: [boy], 0x7d0f: [boy] },
  d4_tower_1f_1: { 0x80ff: [guy, ['boy wonder', 'girl wonder', 'wonder kid'], ['boyish', 'girlish', 'young']] },
  d5_out: { 0x84de: [hes, ['him through without \na fuss', 'her through\nwithout a fuss', 'them through\nwithout a fuss']] },
  d5_factory_1f: { 0x84f2: [boy] },
  d6_fort_1f: { 0x88c6: [boy], 0x88c8: [boy], 0x8925: [boy] },
  d6_fort_b1: { 0x88c9: [guy] },
  d6_out_dome: { 0x88ea: [boy], 0x892a: [boy] },
  d6_dome_1f: { 0x88fb: [guy] },
  d6_out_foot: { 0x8932: [['man of the sea', 'lady of the sea', 'sailor']], 0x8933: [['fellow', 'miss', 'friend']] },
  m1_housea_1f: { 0x8cc8: [friend], 0x8d4f: [brother] },
  m1_housea_2f: { 0x8ccd: [friend], 0x8ccf: [boy] },
  m1_out: { 0x8cdf: [lad], 0x8ce4: [boy], 0x8ce6: [boy] },
  m1_water_colo_field: { 0x8d00: [boy], 0x8d09: [boy] },
  m1_housec_1f: { 0x8d83: [son] },
  m2_out: { 0x909f: [sonny], 0x9107: [["here says he's come", "says she's come", "says they've come"]], 0x9108: [him], 0x9109: [him] },
  m2_hotel_1f: { 0x90cc: [boy] },
  m2_building_3f: { 0x90fc: [guy], 0x91ed: [son] },
  m2_building_4f: { 0x914d: [boy] },
  m2_guild_1f_2: {
    0x9172: [lad], 0x9174: [lad], 0x923b: [lad], 0x923d: [lad], 0x923e: [lad],
    0x9242: [lad], 0x9243: [lad], 0x9245: [lad], 0x9293: [lad], 0x9294: [lad],
  },
  m2_police_1f: { 0x91de: [boy, son] },
  m2_building_2f: { 0x91e8: [['guy', 'girl', 'star']], 0x91e9: [boy, him] },
  m2_building_1f: { 0x925b: [['dude', 'miss', 'bud']], 0x925c: [['dude', 'miss', 'bud']] },
  m3_housea_1f: { 0x949c: [son] },
  m3_housec_1f: { 0x94ac: [['he arrives', 'she arrives', 'they arrive']], 0x9516: [['handsome', 'lovely', 'great']], 0x9521: [lad] },
  m3_out: { 0x9509: [['fellow', 'girl', 'kid']], 0x950b: [guy] },
  m3_housed_1f: { 0x9510: [boy] },
  m5_labo_2f: {
    0x9c4a: [['young lad', 'young lady', 'young person']], 0x9c4b: [lad], 0x9cd3: [brother], 0x9dc8: [lad], 0x9e0e: [brother],
    0x9e16: [['son and daughter', 'daughters', 'children']],
  },
  m5_apart_1f: {
    0x9c8d: [brother], 0x9c8e: [his, ['the run\nof', 'the\nrun of', 'the\nrun of']],
    0x9c91: [brother], 0x9cb9: [brother], 0x9d92: [brother], 0x9da0: [brother],
    0x9db2: [brother], 0x9db3: [brother], 0x9dc9: [brother], 0x9dd4: [brother], 0x9ddc: [brother], 0x9de8: [brother],
    0x9df4: [brother], 0x9df8: [brother],
  },
  m5_out: { 0x9cae: [brother, him, he], 0x9e1e: [brother], 0x9e21: [brother], 0x9e42: [brother] },
  m5_labo_1f: { 0x9cbf: [brother], 0x9d1a: [brother], 0x9d26: [brother, himself], 0x9d4b: [brother], 0x9d59: [brother] },
  m5_apart_2f: { 0x9d70: [brother], 0x9da3: [son], 0x9e2c: [brother] },
  m6_out: {
    0xa029: [brother], 0xa02a: [brother], 0xa03a: [brother], 0xa03b: [brother], 0xa050: [boy], 0xa054: [lad],
    0xa058: [lad], 0xa0b2: [brother], 0xa0cc: [['the man', 'the hero', 'the hero']], 0xa18b: [lad],
  },
  m6_crab_1f: { 0xa076: [lad] },
  m6_houseb: {
    0xa0c1: [brother], 0xa0e3: [brother, ['by himself without', 'by herself without', 'alone without']],
    0xa0e5: [brother, himself], 0xa105: [brother], 0xa106: [boy], 0xa125: [brother],
  },
  m6_junk_1f: { 0xa13e: [friend], 0xa18f: [brother] },
  m6_tower_top: { 0xa168: [stammer], 0xa17a: [lad], 0xa182: [stammer], 0xa188: [stammer] },
  m6_tower_2f: { 0xa185: [lad] },
  s1_out: { 0xa418: [boy], 0xa419: [boy] },
  s1_shop_1f: { 0xa421: [guy], 0xa422: [guy], 0xa42f: [boy] },
  s2_building_2f_2: { 0xa811: [he], 0xa81b: [him] },
  s3_labo_1f: { 0xabfc: [brother], 0xac50: [brother], 0xac51: [brother], 0xac56: [brother], 0xac65: [brother], 0xac6e: [brother] },
  s3_out: { 0xac06: [boy], 0xac0b: [brother], 0xac1b: [him], 0xac4c: [brother], 0xac4d: [brother], 0xac4f: [brother], 0xac5c: [brother], 0xac76: [brother] },
  s3_labo_b1low: { 0xac69: [lad] },
  esaba_b: { 0xb1bd: [lad] },
  d2_pc_1f: { 0xc79d: [lad], 0xc7a1: [lad, ['much for\nme', 'much\nfor me', 'much\nfor me']] },
  s3_labo_b1up: { 0xc9c7: [brother], 0xc9c8: [brother] },
  esaba_a: { 0xd6d9: [hes], 0xd6da: [boy], 0xd6db: [boy] },
  esaba_c: { 0xd6ef: [boy], 0xd6f1: [boy], 0xd6f4: [boy] },
  'main.dol': { 0xd485: [boy], 0xd488: [boy, his] },
};

module.exports = { colosseum, xd };
