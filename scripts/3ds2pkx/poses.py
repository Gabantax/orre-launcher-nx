"""Menu pictures posed by hand, by National Pokédex number: (its normal one's, its shiny one's), None for the usual
picture (convert._portraits: the idle animation's first frame). Colosseum's own shiny icons have a pose and an
expression of their own, so these take a shiny's from another of its battle motions, and turn a Pokémon whose face the
usual view misses (such as Litwick) towards the viewer.

`face` and `body` are the poses of the two pictures: (battle motion, frame, degrees turned, degrees tilted towards the
viewer); no `body` is the face's. `crop` moves the face's frame (portrait.render); `mirror` draws the face the other way round.
`eyes`, a (battle motion, frame), gives both pictures the eyes and mouth it has there, in place of their poses' own.
For a separate body pose, body_eye_center mirrors the open half of the idle eye across that U coordinate.
Alternate forms (make_pack.make_forms) keep the usual picture, but for those in FORMS, by (number, form).
"""


def _pose(face, body=None, crop=None, mirror=False, eyes=None, body_eye_center=None):
    return {'face': face, 'body': body, 'crop': crop, 'mirror': mirror, 'eyes': eyes,
            'body_eye_center': body_eye_center}


PICTURES = {
    495: (None, _pose((12, 5, 30, 0), crop=(1.05, -0.16, 0.06))),   # Snivy
    500: (None, _pose((3, 9, 0, 0))),       # Emboar
    518: (_pose((0, 0, 70, -45), crop=(0.88, 0, 0)),   # Musharna
          _pose((6, 7, 50, -50), crop=(1.02, 0.02, 0))),
    533: (_pose((0, 0, -28, -12), crop=(1.15, 0, 0.08)),   # Gurdurr
          _pose((12, 15, -15, 0), crop=(1.1, 0, 0.05))),
    543: (_pose((0, 0, 0, -3), (0, 0, -15, -25), crop=(1.15, -0.07, 0.22)),   # Venipede
          _pose((3, 9, 0, 0), crop=(1.1, 0, 0))),
    544: (_pose((0, 0, 45, -10), crop=(1.1, 0, 0)),   # Whirlipede
          _pose((12, 12, 45, 0), crop=(1.1, 0, 0))),
    545: (_pose((0, 0, 0, 0), crop=(1.0, 0, 0.1)),   # Scolipede
          _pose((12, 43, -20, -15), (12, 43, -10, 0), crop=(1.15, 0, 0.1))),
    551: (_pose((0, 0, -4, 0), crop=(0.92, -0.05, 0)),   # Sandile
          _pose((12, 12, 0, -20), crop=(1.08, 0, 0))),
    552: (_pose((0, 0, -12, -15), crop=(1.1, 0, 0)),   # Krokorok
          _pose((12, 12, 5, 0), crop=(1.08, 0, 0))),
    562: (_pose((0, 0, 10, 10), (0, 0, 20, 0), crop=(1.25, 0, 0.03)),   # Yamask
          _pose((12, 48, 0, 0), crop=(1.45, 0.1, -0.05))),
    566: (_pose((0, 0, 35, -10), crop=(1.1, 0.03, 0)),   # Archen
          _pose((12, 27, 0, 0), (3, 10, 10, 0), crop=(1.1, 0, 0))),
    571: (None, _pose((12, 12, 0, 0), (16, 12, 0, 0))),   # Zoroark
    581: (_pose((0, 0, 0, -40), (0, 0, 0, -15), crop=(1.1, 0, 0)),   # Swanna
          _pose((6, 12, 0, 0), (6, 6, 0, 0), crop=(1.15, 0, 0))),
    591: (_pose((0, 0, 0, -22), crop=(0.9, 0, 0.02)),   # Amoonguss
          _pose((12, 13, 0, -10), crop=(0.85, 0, 0.05))),
    594: (_pose((0, 0, 50, 0), crop=(0.85, -0.04, -0.02)),   # Alomomola
          _pose((16, 8, -15, 0), crop=(1.15, 0.12, 0))),
    602: (_pose((0, 0, 25, -5), crop=(0.57, 0.01, 0.07)),   # Tynamo
          _pose((16, 14, 0, 0), crop=(0.54, 0.01, 0.08))),
    603: (_pose((0, 0, 0, -25), (0, 0, 0, -15), crop=(1.35, 0, 0)),   # Eelektrik
          _pose((16, 12, -15, -15), (16, 12, 0, 0), crop=(1.2, 0, 0))),
    604: (_pose((0, 0, 5, 5), crop=(1.5, 0.1, 0.05)),   # Eelektross
          _pose((12, 28, 10, 0), (8, 32, 0, 0), crop=(1.5, 0.1, 0.05))),
    605: (_pose((17, 18, -25, -35), (16, 8, -20, -15), crop=(0.62, 0, 0.1)),   # Elgyem
          _pose((12, 26, -5, -32), (12, 26, -20, -15), crop=(0.82, -0.02, 0.07))),
    606: (_pose((8, 18, -35, -55), crop=(0.64, 0, 0.11)),   # Beheeyem
          _pose((12, 12, -20, -25), crop=(0.8, -0.04, 0.14))),
    607: (_pose((0, 0, -70, 0), (0, 0, -60, 0), crop=(0.78, 0, 0.06)),   # Litwick
          _pose((16, 7, -60, 0), (16, 7, -55, 0), crop=(0.78, 0, 0.06), mirror=True)),
    611: (_pose((0, 0, 0, 0), (0, 0, -5, -15), crop=(1.0, 0, 0.1)),   # Fraxure
          _pose((3, 9, 0, 0), crop=(0.9, 0.04, 0.06))),
    612: (_pose((22, 21, 0, -15), (0, 0, 0, 0), crop=(1.4, 0, 0)),   # Haxorus
          _pose((0, 0, -25, -20), (3, 4, 0, 0), crop=(1.35, 0, 0))),
    615: (_pose((0, 0, -25, 0), crop=(1.0, 0, 0)),   # Cryogonal
          _pose((17, 30, 0, 0), crop=(1.0, 0, 0))),
    616: (_pose((0, 0, 80, -18), (0, 0, 0, 0), crop=(1.6, 0.04, 0.46)),   # Shelmet
          _pose((4, 12, -30, 0), (5, 6, 0, 0), crop=(1.1, 0, 0))),
    618: (_pose((0, 0, -18, 60), (0, 0, -20, 60), crop=(0.6, 0, 0.16)),   # Stunfisk
          _pose((8, 22, -28, 20), crop=(0.6, 0, 0.16))),
    626: (_pose((0, 0, 15, -25), (0, 0, 10, -13), crop=(1.15, -0.05, 0.12)),   # Bouffalant
          _pose((3, 7, 0, 0), crop=(0.95, 0, 0))),
    631: (_pose((0, 0, 20, -12), crop=(1.3, -0.05, -0.05)),   # Heatmor
          _pose((1, 36, 0, -25), (1, 38, 20, -12), crop=(1.15, 0.17, -0.14), eyes=(8, 25))),
    633: (_pose((0, 0, 0, 0), (12, 22, 4, -10), crop=(0.6, 0.08, -0.2)),   # Deino
          _pose((3, 9, 5, -12), (17, 18, -15, -10), crop=(0.86, 0.06, 0.02))),
    637: (_pose((0, 0, -10, -20), (0, 0, 0, 0), crop=(1.15, 0, 0.05)),   # Volcarona
          _pose((17, 42, -20, -15), (13, 36, -15, -15), crop=(1.15, 0, 0.05))),
    # Reshiram's outstretched wings shrink its body in the square box icon. Use frames mid-wingbeat.
    643: (_pose((0, 0, 20, -15), (8, 27, -26, -16), crop=(1.3, -0.04, 0.08)),
          _pose((0, 0, -10, -35), (8, 28, -34, -18), crop=(1.25, 0, 0.1))),
    644: (_pose((0, 0, 0, 0), (0, 0, 14, -12), crop=(1.13, -0.04, 0.11)),   # Zekrom
          _pose((0, 0, 20, -15), (12, 24, 0, -12), crop=(1.22, -0.04, 0.06))),
    646: (_pose((0, 0, -5, -15), (0, 0, 15, -15), crop=(1.5, 0, 0.15)),   # Kyurem
          _pose((0, 0, -28, -30), (8, 64, 0, 0), crop=(1.35, 0, 0.08))),
    652: (_pose((0, 0, 10, -30), (0, 0, 10, -15), crop=(1.15, 0, 0)),   # Chesnaught
          _pose((12, 24, 0, -15), (16, 6, 0, 0), crop=(1.2, 0, 0))),
    656: (None, _pose((16, 7, 0, 0))),      # Froakie
    660: (_pose((0, 0, -20, 0)),   # Diggersby
          _pose((8, 15, 0, 0), (12, 15, 0, 0), crop=(1.1, 0, 0))),
    671: (_pose((0, 0, 0, -35), (0, 0, 0, -20), crop=(1.3, 0, 0)),   # Florges
          _pose((12, 21, 0, -25), (12, 21, 0, -10), crop=(1.3, 0, 0))),
    689: (_pose((0, 0, -15, -25), (0, 0, 0, -15), crop=(0.95, 0, 0.05)),   # Barbaracle
          _pose((12, 18, 0, -10), (8, 21, 0, 0), crop=(0.95, 0, 0.05), eyes=(16, 1))),
    690: (None, _pose((16, 6, 0, 0), crop=(1.25, -0.07, 0.03))),   # Skrelp
    691: (_pose((0, 0, 30, -20), crop=(1.2, 0.05, 0.15)),   # Dragalge
          _pose((12, 16, 0, 0), (8, 32, 0, 0), crop=(1.1, 0, 0))),
    695: (_pose(None, (0, 0, 0, -15)),   # Heliolisk
          _pose((22, 21, 0, 0), crop=(1.7, 0, 0))),
    700: (None, _pose((13, 28, 0, 0))),     # Sylveon
    702: (_pose((0, 0, 0, 0), crop=(0.78, 0.02, 0.03)),   # Dedenne
          _pose((16, 7, 0, 0), (16, 3, 0, 0), crop=(0.75, 0, 0))),
    709: (_pose((0, 0, -15, -20), (0, 0, -10, -10), crop=(1.4, 0, 0)),   # Trevenant
          _pose((17, 15, -10, -20), (17, 15, 0, 0), crop=(1.35, 0, 0))),
    711: (_pose((0, 0, -35, -12), crop=(0.9, 0, 0)),   # Gourgeist
          _pose((3, 10, -35, -25), (3, 10, -15, 0), crop=(0.9, 0, 0))),
    712: (_pose((0, 0, -10, -5), crop=(0.75, -0.02, 0.14)),   # Bergmite
          _pose((8, 24, 0, 0), crop=(0.75, 0, 0))),
    713: (_pose((0, 0, 0, -20), (0, 0, -10, -14), crop=(1.05, 0, -0.1)),   # Avalugg
          _pose((17, 24, -10, -5), crop=(1.0, 0, -0.1))),
    715: (_pose((0, 0, -20, -38), (0, 0, -10, -20), crop=(1.25, 0, 0.25)),   # Noivern
          _pose((12, 18, -15, -12), (16, 9, -10, 0), crop=(1.3, 0, 0.28))),
    717: (_pose((0, 0, -15, -40), (0, 0, 0, -25), crop=(1.0, 0, 0.04)),   # Yveltal
          _pose((22, 21, 0, 0), (13, 48, 0, 0), crop=(1.2, 0, 0))),
    718: (None, _pose((4, 18, 0, 0), crop=(1.5, 0, 0))),   # Zygarde
    727: (None, _pose((8, 9, 0, 0))),       # Incineroar
    733: (_pose((0, 0, 55, 0), (0, 0, 60, 0), crop=(1.5, 0.15, -0.1)),   # Toucannon
          _pose((4, 7, -30, 0), crop=(1.6, -0.18, -0.08))),
    739: (_pose((0, 0, -10, -20), (3, 14, -20, 0), crop=(1.2, 0, 0.1)),   # Crabrawler
          _pose((12, 16, 0, -5), (3, 7, -30, 0), crop=(1.2, 0, 0.12), body_eye_center=-0.75)),
    745: (None, _pose((12, 22, 0, 0))),     # Lycanroc
    747: (_pose((0, 0, -20, -38), crop=(0.9, 0, 0)),   # Mareanie
          _pose((12, 30, 0, 0))),
    748: (_pose((0, 0, -28, -5), (0, 0, -18, -10), crop=(2.5, 0, 0.45)),   # Toxapex
          _pose((13, 29, -28, 0), (8, 13, -15, -10), crop=(2.5, 0, 0.45))),
    752: (None, _pose((16, 13, -10, 0), (16, 13, 0, 0), crop=(1.3, 0, 0))),   # Araquanid
    756: (_pose((0, 0, -5, -22), crop=(1.15, 0, 0)),   # Shiinotic
          _pose((12, 26, 0, 0), crop=(1.15, 0, 0))),
    768: (_pose((0, 0, -5, -10), (0, 0, -5, -5), crop=(1.35, 0, 0)),   # Golisopod
          _pose((12, 17, 0, 0), (16, 6, 0, 0), crop=(1.35, 0, 0))),
    776: (_pose((0, 0, 0, 0), (0, 0, 50, -10), crop=(1.0, 0.06, 0.1)),   # Turtonator
          _pose((12, 42, -50, -25), (12, 42, 0, 0), crop=(0.85, 0, 0.08))),
    778: (None, _pose((17, 12, -40, 0))),   # Mimikyu
    794: (_pose(None, crop=(1.0, 0.08, -0.12)),   # Buzzwole
          _pose((17, 15, 0, 0), crop=(1.7, 0, 0))),
    795: (_pose((0, 0, 10, -25)),   # Pheromosa
          _pose((8, 33, 0, 0), (9, 36, 0, 0))),
    797: (_pose((0, 0, -28, -15), (0, 0, -28, 0), crop=(0.4, 0, -0.32)),   # Celesteela
          _pose((13, 30, -42, -15), (12, 48, -28, 0), crop=(0.4, 0, -0.33))),
    800: (_pose((0, 0, -15, 0), (0, 0, -10, 0), crop=(0.46, 0, 0.2)),   # Necrozma
          _pose((17, 30, 0, 0), (8, 9, -12, 0), crop=(0.5, 0, 0.18))),
}

FORMS = {
    (711, 3): PICTURES[711],   # Super Size Gourgeist
}
