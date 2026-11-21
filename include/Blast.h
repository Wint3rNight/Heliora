#pragma once

#include <glm/glm.hpp>

// Explosions: the blast wave's maths, for the playground's G to push bodies
// and break pieces with. No physics here, so it's tested on its own.

enum class Explosive { Tnt, CompB, C4 };

// Its mass times this is the TNT that makes the same blast. Comp B 1.32
// (the most cited value; sources run 1.10 to 1.36). C-4 1.20 below
// 1.38 MPa and 1.37 above, 1.19 for impulse (UFC 3-340-02, via Bogosian
// 2016). pressure is the peak overpressure it's asked for, Pa.
float tntEquivalent(Explosive explosive, float pressure, bool impulse);
// How light its smoke is, 0 black to 1 white. TNT's oxygen balance is about
// -74%, RDX's about -22%: the shorter of oxygen, the more of the carbon
// comes out as soot. So TNT's smoke is near black, C-4's (mostly RDX) grey,
// Comp B's (RDX and TNT) between (the shades est.).
float smokeShade(Explosive explosive);

// Hopkinson-Cranz scaled distance, m/kg^(1/3): range over the cube root of
// the TNT mass.
float scaledDistance(float range, float tntKg);

// Peak side-on overpressure, Pa, of a free-air TNT burst at scaled distance
// z (Kinney and Graham, Explosive Shocks in Air, 1985), at sea level.
float peakOverpressure(float z);
// Its positive phase: how long it lasts (s) and its impulse (Pa s) at
// scaled distance z for tntKg of TNT. Kinney and Graham's forms as
// remembered; still to check against a published table (they agree with
// the overpressure: the impulse is near the triangle under the curve).
float positiveDuration(float z, float tntKg);
float positiveImpulse(float z, float tntKg);
// What the blast reflected off a wall facing it gives, over the side-on:
// Rankine-Hugoniot's ratio for a normal reflection in air (gamma 1.4).
float reflectionFactor(float overpressure);

// How fast a blast's impulse (Pa s) throws a body: dv = Cd A I / m, the
// drag form (Glasstone and Dolan), for area A (m^2) facing it and mass m
// (kg); 0 for a body that doesn't move (m 0).
float blastPush(float dragCoefficient, float area, float impulse, float mass);

// A charge: its explosive and how much of it.
struct Charge {
  Explosive explosive = Explosive::C4;
  float mass = 0.57f; // kg of explosive
};
// The M112 demolition block: 0.57 kg of C-4, 2 by 1 by 11 in.
constexpr Charge kM112{Explosive::C4, 0.57f};
