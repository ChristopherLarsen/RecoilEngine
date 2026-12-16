/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Lua piece rotation controls. Argument 1 is the piece projectile id.
#pragma once

namespace KT1::Core::UnitScript {

enum class PieceSpin { Angle, Speed, Vector, Combined };

// The three legacy calls start at argument 2 and default missing numbers
// to zero. The combined call skips flags and leaves nil fields unchanged.
template<class Piece, class Number>
void UpdatePieceSpin(Piece& piece, PieceSpin field, Number number) {
	const bool all = field == PieceSpin::Combined;
	if (all || field == PieceSpin::Angle) piece.spinAngle = number(all ? 3 : 2, all ? piece.spinAngle : 0.0f);
	if (all || field == PieceSpin::Speed) piece.spinSpeed = number(all ? 4 : 2, all ? piece.spinSpeed : 0.0f);
	if (all || field == PieceSpin::Vector) {
		const int first = all ? 5 : 2;
		piece.spinVec.x = number(first, all ? piece.spinVec.x : 0.0f);
		piece.spinVec.y = number(first + 1, all ? piece.spinVec.y : 0.0f);
		piece.spinVec.z = number(first + 2, all ? piece.spinVec.z : 0.0f);
	}
}

// The renderer owns the attached-pose bit. Reading and writing the visible
// flags must neither detach an animated mesh nor hide a detached piece.
constexpr unsigned PieceFlags(unsigned oldFlags, unsigned requested, unsigned attached) {
	return (oldFlags & attached) | (requested & ~attached);
}

} // namespace KT1::Core::UnitScript
