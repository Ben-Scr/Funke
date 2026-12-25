"""All surface colours of the game. Swatches.png holds one cell for each name; Swatch.wgsl reads the row to know how a cell behaves:
rows 0-7 plain, 8-9 leaves (four tones in a row, light to dark), 12 times the colour of the renderer, 13 windows, 14 switched lamps (see Swatch.wgsl for the bits), 15 always glows."""
PLAIN = dict(
    # ground
    road="5f5964", road_d="565060", road_l="6a636d", line="efe8d6", yellow="dca53c", walk="dfd2b6", walk_d="cdbf9f", lot="c0b29b", lot_d="b2a38c", concrete="b9b4ab", concrete_d="98938f",
    grass="79ab46", grass_d="689a3d", grass_l="8abb52", dirt="a98a5e", dirt_d="987a52", sand="ecdba9", sand_d="dcc68d", sand_w="c2a877", rock="8b8890", rock_d="6c6a78",
    # buildings and things
    white="f3eee0", cream="efdcb2", ink="231f3a", black="2a2740", grey1="c4c6cf", grey2="9c9fb0", grey3="757890", grey4="555873", grey5="3b3c57",
    pink="e58f9b", pink_d="c66d82", peach="f0b48a", mint="9ed2bb", mint_d="6fae9d", sky="9cc7e0", butter="f0cf74", teal="2f9c97", teal_d="22716f", navy="33406f", lilac="9d8cc4",
    red="d24a3e", red_d="9f3441", orange="ea8c35", gold="edb53d", green="4e9a52", green_d="35694a", blue="3f74c4", blue_d="2d4f92",
    brick="b45f48", brick_d="944a40", roof_r="b9593f", roof_rd="9d4838", roof_n="6b5a63", roof_nd="594b57", roof_g="4d7f66", roof_gd="3f6b58", tin="b5bcc4", tin_d="929aa8", tar="454259", tar_l="54516a", tar_d="38354b",
    wood="9a6842", wood_d="75492f", wood_l="c08e5a", bark="8e5f45", bark_d="6c4438", bark_l="ab7a55", pole="6b4538", pole_d="4f3230",
    steel="8790a6", steel_d="5d657f", lamp="3b4468", lamp_d="2b3152", rust="a8603a", tyre="27253a", rim="a9aebd", rim_d="70758c", chrome="d5dae2",
    glass="35476f", glass_l="6f94bd", glass_d="24304f", pool="58c9cf", pool_l="8fe3de", paper="f7f3e6",
    # people
    shades="2a2740", sole="57506a", shoe="f0e9da")
RAMPS = dict(leaf=("a9c35c", "77a651", "47834f", "2f5f4c"), palm=("8fd05a", "5bb052", "2f8450", "22594a"), flame=("f4683f", "dd4433", "a93040", "41684a"), bush=("8ab552", "5f9750", "3f7550", "2f5648"),
    hedge=("7fae4c", "5c9148", "417249", "305745"), tuft=("9cc858", "86b84e", "5f9143", "487a42"), rose=("f3a9b0", "e07f93", "6b9a52", "3f7550"), dry=("c9bf6a", "a9a158", "7c7f4c", "5b6446"))
# row 12: shades of a colour that the renderer brings along: its own, then for people a second one for patterns and hair, and the skin
PAINT = dict(paint_l="ffffff", paint="e4e4e4", paint_d="bcbcbc", paint_x="848484", two_l="ffffff", two="e4e4e4", two_d="bcbcbc", two_x="848484", skin_l="ffffff", skin="f2f2f2", skin_d="cfc6c6", skin_x="a89a9e")
WINDOW = dict(win="33406b", win_l="5f86b4", win_shop="456a94")
SWITCHED = dict(brake="b52c3e", head="fbf0c0", siren_r="ff4a4a", siren_b="4a86ff", bulb="ffe9b8", blink_l="ff9a2e", blink_r="ff9a2e", sig_r="ff4a42", sig_y="ffc23c", sig_g="5cf08a")
GLOW = dict(neon_r="ff5f5a", neon_y="ffd350", neon_b="5cc4ff", neon_g="86f59a", neon_p="ff84cc", neon_w="fff6dc")
assert len(PLAIN) <= 128, len(PLAIN)
CELLS = {n: (i % 16, i // 16, c) for i, (n, c) in enumerate(PLAIN.items())}
for i, (n, tones) in enumerate(RAMPS.items()):
    CELLS[n] = (i % 4 * 4, 8 + i // 4, tones[0])
for row, group in ((12, PAINT), (13, WINDOW), (14, SWITCHED), (15, GLOW)): CELLS |= {n: (i, row, c) for i, (n, c) in enumerate(group.items())}
rgb = lambda h: tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))
def uv(name): c = CELLS[name]; return ((c[0] + .5) / 16, (c[1] + .5) / 16)
