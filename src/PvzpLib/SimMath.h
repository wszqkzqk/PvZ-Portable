/*
 * Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This file is part of PvZ-Portable.
 *
 * PvZ-Portable is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * PvZ-Portable is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with PvZ-Portable. If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef PVZP_PVZPLIB_SIMMATH_H
#define PVZP_PVZPLIB_SIMMATH_H

#include <cmath>
#include <utility>

// Networked co-op needs the same results on every machine, down to the last bit, but the C libraries of the platforms
// round these functions differently. Everything here consists of basic double operations, which IEEE 754 defines exactly.
// Requires -ffp-contract=off.
namespace SimMath
{
inline double SinTaylor(double r)
{
	const double z = r * r;
	double s = 1.0;
	for (int n = 18; n >= 2; n -= 2)	// up to r^19
		s = 1.0 - z * s / (n * (n + 1.0));
	return r * s;
}

inline double CosTaylor(double r)
{
	const double z = r * r;
	double s = 1.0;
	for (int n = 19; n >= 1; n -= 2)	// up to r^20
		s = 1.0 - z * s / (n * (n + 1.0));
	return s;
}

// theQuarter: 0 for the sine, 1 for the cosine
inline float SinQuarter(float theAngle, int theQuarter)
{
	const double x = theAngle;
	if (!(x > -1.0e6 && x < 1.0e6))
		return 0.0f;
	const int n = static_cast<int>(x * 0.63661977236758134308 + (x < 0.0 ? -0.5 : 0.5));
	const double r = (x - n * 1.57079632673412561417) - n * 6.07710050650619224932e-11;	// pi/2 in two parts
	switch ((n + theQuarter) & 3)
	{
	case 0:		return static_cast<float>(SinTaylor(r));
	case 1:		return static_cast<float>(CosTaylor(r));
	case 2:		return static_cast<float>(-SinTaylor(r));
	default:	return static_cast<float>(-CosTaylor(r));
	}
}

inline float Sin(float theAngle) { return SinQuarter(theAngle, 0); }
inline float Cos(float theAngle) { return SinQuarter(theAngle, 1); }

inline float Atan2(float theY, float theX)
{
	constexpr double QUARTER_PI = 0.78539816339744830962;
	double a = std::fabs(static_cast<double>(theY)), b = std::fabs(static_cast<double>(theX));
	const bool aSteep = a > b;
	if (aSteep)
		std::swap(a, b);
	double t = b > 0.0 ? a / b : 0.0;
	const bool aUpper = t > 0.41421356237309504880;
	if (aUpper)
		t = (t - 1.0) / (t + 1.0);
	const double z = t * t;
	double s = 0.0;
	for (int n = 43; n >= 1; n -= 2)
		s = 1.0 / n - z * s;
	double r = t * s;
	if (aUpper)
		r += QUARTER_PI;
	if (aSteep)
		r = 2.0 * QUARTER_PI - r;
	if (std::signbit(theX))
		r = 4.0 * QUARTER_PI - r;
	return static_cast<float>(std::signbit(theY) ? -r : r);
}
}

#endif
