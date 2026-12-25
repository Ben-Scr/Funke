"""Shapes of the weapons, drawn into a model: the barrel or blade points to +Y, up is +Z, the hand holds them at 0. A little larger than real, so they can be read.
A new weapon is one more function here and in HOLD, then a WeaponData (see build_all.py). Used by blender_weapons.py (lying around) and blender_people.py (in the hand)."""
def bat(m): m.b(0, -.05, -.035, .07, .26, .07, "black"); m.b(0, .22, -.04, .08, .3, .08, "wood_l"); m.b(0, .58, -.055, .11, .44, .11, "wood_l", "wood")
def knife(m): m.b(0, 0, -.035, .08, .16, .08, "black"); m.b(0, .1, -.045, .1, .05, .1, "grey2"); m.b(0, .25, -.03, .06, .28, .08, "chrome", "white")
def pistol(m): m.b(0, .12, .02, .08, .34, .09, "grey4", "grey3"); m.b(0, 0, -.12, .08, .11, .15, "black"); m.b(0, .29, .035, .06, .03, .05, "ink")
def revolver(m): m.b(0, .22, .04, .07, .3, .07, "chrome", "white"); m.b(0, .06, .01, .12, .15, .12, "grey2", "grey1"); m.b(0, -.04, -.12, .08, .11, .16, "wood", "wood_l")
def smg(m): m.b(0, .1, .01, .1, .42, .12, "black", "grey4"); m.b(0, .36, .04, .06, .16, .06, "grey4"); m.b(0, .16, -.2, .07, .09, .22, "grey4"); m.b(0, -.02, -.12, .08, .1, .14, "ink"); m.b(0, -.2, .02, .06, .2, .07, "grey5")
def shotgun(m): m.b(0, .42, .05, .08, .74, .07, "steel_d", "steel"); m.b(0, .42, -.02, .1, .26, .08, "wood", "wood_l"); m.b(0, .02, 0, .1, .22, .12, "grey5", "grey4"); m.b(0, -.22, -.07, .09, .3, .14, "wood", "wood_l")
def rifle(m): m.b(0, .1, 0, .1, .5, .12, "grey5", "grey4"); m.b(0, .52, .03, .07, .42, .07, "black", "grey4"); m.b(0, .4, -.01, .1, .2, .11, "teal_d", "teal"); m.b(0, .16, -.2, .07, .12, .22, "black"); m.b(0, -.26, -.06, .09, .28, .15, "teal_d", "teal"); m.b(0, .08, .13, .07, .22, .07, "ink", "steel_d"); m.b(0, -.02, -.12, .07, .09, .13, "ink")
SHAPES = dict(Bat=bat, Knife=knife, Pistol=pistol, Revolver=revolver, Smg=smg, Shotgun=shotgun, Rifle=rifle)
HOLD = dict(Bat=-52)                                   # degrees in the hanging hand; without an entry straight down, so it points ahead when the arm is raised
