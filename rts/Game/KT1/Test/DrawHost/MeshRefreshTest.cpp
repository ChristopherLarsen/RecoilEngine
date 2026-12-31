/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/DrawHost/MeshRefresh.h"
#include "Game/KT1/Core/DrawHost/MinimapModel.h"
#include "Game/KT1/Core/DrawHost/ViewerSight.h"
#include "Game/KT1/Core/DrawHost/CameraCourse.h"
#include <array>
#include <limits>

KT1_CASE("ASYNCVIEW-GEOMETRY", "mesh frames require both passes, an advancing bounded pose and complete instance ranges") {
	using namespace KT1::Core::DrawHost;
	struct Draw { unsigned indexCount, instanceCount, baseInstance; };
	std::array<Draw,2> commands{{{6,2,0},{12,4000,2}}};
	KT1_CHECK(ValidInstances(commands,4002));
	KT1_CHECK(!ValidInstances(commands,4001));
	KT1_CHECK(!ValidInstances(commands,4003));
	commands[1].baseInstance = 1;
	KT1_CHECK(!ValidInstances(commands,4002));
	commands[1] = {0,4000,2};
	KT1_CHECK(!ValidInstances(commands,4002));
	for (int mask=0; mask<16; ++mask) {
		KT1_CHECK(MeshRefresh(mask&1,mask&2,mask&4,mask&8,0.1f,0.8f) == (mask==15));
	}
	for (float t: {-1.f,0.f,0.4f,0.5f,1.1f,std::numeric_limits<float>::quiet_NaN()})
		KT1_CHECK(!MeshRefresh(true,4000,true,true,0.5f,t));
}

KT1_CASE("ASYNCVIEW-COURSE", "the camera's course: its points, a turn over north, a stop at the end, and what a full picture still has to pan") {
	using namespace KT1::Core::DrawHost;
	CameraCourse c;
	for (int i = 0; i < CameraCourse::POINTS; ++i) {
		c.at[i].eye = {100.f * i, 500.f - 10.f * i, 0.f};
		c.at[i].heading = 3.1f + 0.05f * i;             // over pi, where a heading wraps
		if (c.at[i].heading > 3.14159265f) c.at[i].heading -= 6.283185307f;
		c.at[i].width = 1000.f / (i + 1);
	}
	for (int i = 0; i < CameraCourse::POINTS; ++i) {
		const auto p = c.At(i * CameraCourse::STEP_MS);
		KT1_CHECK(std::abs(p.eye[0] - 100.f * i) < 1e-3f && std::abs(p.width - 1000.f / (i + 1)) < 1e-3f);
	}
	float last = -1.f, heading = c.at[0].heading;
	for (float ms = 0.f; ms <= CameraCourse::LENGTH_MS; ms += 7.f) {
		const auto p = c.At(ms);
		KT1_CHECK(p.eye[0] > last);
		KT1_CHECK(std::abs(Turned(heading, p.heading)) < 0.01f);   // never the long way round
		last = p.eye[0]; heading = p.heading;
	}
	KT1_CHECK(c.At(9999.f).eye[0] == c.at.back().eye[0]);
	KT1_CHECK(c.At(-5.f).eye[0] == 0.f && c.At(std::numeric_limits<float>::quiet_NaN()).eye[0] == 0.f);

	// pictures that showed 30 of 100 ms leave 70: together one frame's pan; more than the frame leaves none, never a way back
	KT1_CHECK(std::abs(HoldLeft(30.f, 100.f) - 0.7f) < 1e-6f);
	KT1_CHECK(HoldLeft(0.f, 100.f) == 1.f && HoldLeft(130.f, 100.f) == 0.f && HoldLeft(10.f, 0.f) == 1.f);
}

KT1_CASE("ASYNCVIEW-COURSE-VIEW", "a view moved along its course is the view of its new point, and finds the old pixel of what it shows") {
	using namespace KT1::Core::DrawHost;
	const auto put = [](const ViewMatrix& m, std::array<double,3> v) {
		std::array<double,4> r{};
		for (int j=0;j<4;++j) r[j]=m[j]*v[0]+m[4+j]*v[1]+m[8+j]*v[2]+m[12+j];
		return r;
	};
	const auto view = [](const CameraPoint& p) {
		CameraView v;
		const double n=10, f=40000, y=1/std::tan(p.fov*0.00872664626), x=y/1.7777778;
		v.eye=p.eye; v.view=Narrow(ViewOf(p)); v.viewInv=Narrow(InverseViewOf(p));
		v.proj={float(x),0,0,0, 0,float(y),0,0, 0,0,float(-(f+n)/(f-n)),-1, 0,0,float(-2*f*n/(f-n)),0};
		v.projInv={float(1/x),0,0,0, 0,float(1/y),0,0, 0,0,0,float(-(f-n)/(2*f*n)), 0,0,-1,float((f+n)/(2*f*n))};
		v.vp=Narrow(Times(v.proj,v.view)); v.vpInv=Narrow(Times(v.viewInv,v.projInv));
		return v;
	};
	CameraPoint a, b;
	a.eye={9000,1500,12000}; a.pitch=2.6f; a.heading=0.4f; a.fov=37;
	b.eye={9070,1320,11950}; b.pitch=2.55f; b.heading=0.42f; b.fov=38;
	const auto was=view(a), want=view(b), got=MoveView(was,a,b);
	const auto ahead=put(was.view,{a.eye[0]+std::sin(2.6)*std::sin(0.4),a.eye[1]+std::cos(2.6),a.eye[2]-std::sin(2.6)*std::cos(0.4)});
	KT1_CHECK(std::abs(ahead[0])<1e-3 && std::abs(ahead[1])<1e-3 && std::abs(ahead[2]+1)<2e-3);   // the engine's forward is straight ahead
	for (int x=-2;x<=2;++x) for (int z=-2;z<=2;++z) {
		const std::array<double,3> p{9000+400*std::sin(0.4)+x*200., 60.*x, 12000-900+z*200.};
		const auto o=put(was.vp,p), w=put(want.vp,p), g=put(got.vp,p);
		KT1_CHECK(std::abs(w[0]/w[3]-g[0]/g[3])<2e-5 && std::abs(w[1]/w[3]-g[1]/g[3])<2e-5 && std::abs(w[2]/w[3]-g[2]/g[3])<2e-5);
		const auto n=put(got.reproject,{o[0]/o[3],o[1]/o[3],o[2]/o[3]});
		KT1_CHECK(std::abs(n[0]/n[3]-w[0]/w[3])<1e-3 && std::abs(n[1]/n[3]-w[1]/w[3])<1e-3);
	}
	const auto still=MoveView(was,a,a);
	for (int i=0;i<16;++i) KT1_CHECK(std::abs(still.vp[i]-was.vp[i])<=1e-3f*std::max(1.f,std::abs(was.vp[i])));
	for (int i=0;i<16;++i) KT1_CHECK(std::abs(still.reproject[i]-float(i%5==0))<1e-3f);
}

KT1_CASE("ASYNCVIEW-COURSE-REFRESH", "a camera on its course redraws units that stand, never at an earlier pose") {
	using namespace KT1::Core::DrawHost;
	KT1_CHECK(MeshRefresh(true,4,true,true,1.f,1.f,true));
	KT1_CHECK(!MeshRefresh(true,4,true,true,1.f,1.f));
	KT1_CHECK(!MeshRefresh(true,4,true,true,0.8f,0.7f,true));
	KT1_CHECK(!MeshRefresh(true,4,false,true,1.f,1.f,true));
}

KT1_CASE("ASYNCVIEW-CAMERA", "camera translations preserve inverse projection and reject large or invalid shifts") {
	using namespace KT1::Core::DrawHost;
	KT1_CHECK(!SafePan({0,0,0}));
	KT1_CHECK(!SafePan({17,0,0}));
	KT1_CHECK(!SafePan({std::numeric_limits<float>::quiet_NaN(),1,0}));
	KT1_CHECK(SafePan({0,16,0}));
	// Non-affine invertible projection with w=-z and z'=1.
	const ViewMatrix p{2,0,0,0, 0,4,0,0, 0,0,0,-1, 0,0,1,0};
	const ViewMatrix inv{0.5f,0,0,0, 0,0.25f,0,0, 0,0,0,1, 0,0,-1,0};
	for (int k=-256;k<=256;++k) {
		PanStep d{k/32.f, k/64.f, k/128.f};
		auto a=ShiftView(p,d), b=ShiftInverse(inv,d);
		KT1_CHECK(a[12]==-2*d[0] && a[13]==-4*d[1] && a[15]==d[2]);
		for (int i=0;i<4;++i) for (int j=0;j<4;++j) {
			float cell=0;
			for (int q=0;q<4;++q) cell+=a[q*4+i]*b[j*4+q];
			KT1_CHECK(cell==float(i==j));
		}
	}
}

KT1_CASE("MINIMAP-MODEL-HIDDEN", "DS-000087: a hidden unit or prop, or a unit kept off the minimap, has no model there") {
	using namespace KT1::Core::DrawHost;
	KT1_CHECK(OnMinimap({false, false, true}));
	KT1_CHECK(!OnMinimap({true, false, true}));    // stored in a carrier, or a prop under a building
	KT1_CHECK(!OnMinimap({false, true, true}));    // Spring.SetUnitNoMinimap
	KT1_CHECK(!OnMinimap({false, false, false}));  // an enemy out of sight
}

KT1_CASE("VIEWER-REMEMBERED", "INT-006 v4 R1, DS-000116: a structure seen before stays known with no sight and no radar; a mobile unit does not") {
	using namespace KT1::Core::DrawHost;
	KT1_CHECK(Exists(SIGHT_BEFORE, true) && TypeKnown(SIGHT_BEFORE, true) && KnownBefore(SIGHT_BEFORE, true));
	KT1_CHECK(!Exists(SIGHT_BEFORE, false) && !TypeKnown(SIGHT_BEFORE, false) && !KnownBefore(SIGHT_BEFORE, false));
	KT1_CHECK(!Exists(0, true) && !TypeKnown(0, true));
	const int contact = SIGHT_RADAR | SIGHT_TRACKED;   // never seen
	for (const bool immobile: {false, true}) {
		KT1_CHECK(Exists(contact, immobile) && !TypeKnown(contact, immobile) && !KnownBefore(contact, immobile));
		KT1_CHECK(Exists(contact | SIGHT_BEFORE, immobile) && TypeKnown(contact | SIGHT_BEFORE, immobile));
		KT1_CHECK(Exists(SIGHT_NOW, immobile) && TypeKnown(SIGHT_NOW, immobile));
	}
}
