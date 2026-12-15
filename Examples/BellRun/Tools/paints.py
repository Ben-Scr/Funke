import json
from funke_kit import PROJECT

palette = json.loads((PROJECT/'Design/palette.json').read_text())
tokens = palette['tokens']
wood = palette['ramps']['wood']


def paint(hex_color, roughness=.72, metallic=0, glow=0):
    rgb = [(int(hex_color[i:i+2],16)/255)**2.2 for i in [1,3,5]]
    return dict(rgb=rgb,roughness=roughness,metallic=metallic,glow=glow)


paints = {
    'Cream':paint(tokens['text'],.35), 'Red':paint('#F6381D',.17,.12),
    'Brass':paint(tokens['gold'],.22,.64,.14), 'Bronze':paint('#A45915',.32,.42),
    'Iron':paint('#384457',.39,.24), 'Glass':paint('#39798B',.24,.15),
    'Light':paint('#FFE554',.2,0,6), 'Cloud':paint('#F2FBFF',.85,0,.33),
    'Sea':paint('#08B3C9',.44,0,.17), 'Surf':paint('#A9FFF7',.3,0,.29),
    'Teal':paint('#1ACADA',.4,0,.22), 'Lagoon':paint('#129FBA',.4,0,.14),
    'Grass':paint('#92CA46'), 'Pine':paint('#30976C'), 'Stone':paint('#8D9296'),
    'Rock':paint('#60667A'), 'Oak':paint('#D68F4D'), 'Birch':paint('#ECB372'),
    'Honey':paint('#E7A463'), 'Cedar':paint(wood[1]), 'Walnut':paint('#874628')
}
