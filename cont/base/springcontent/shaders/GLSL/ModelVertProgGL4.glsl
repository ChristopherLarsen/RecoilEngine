#version 430 core

layout (location = 0) in vec3 pos;
layout (location = 1) in vec3 normal;
layout (location = 2) in vec3 T;
layout (location = 3) in vec3 B;
layout (location = 4) in vec4 uv;
layout (location = 5) in uvec3 bonesInfo; //boneIDsLow, boneWeights, boneIDsHigh

layout (location = 6) in uvec4 instData;
// u32 matOffset
// u32 uniOffset
// u32 {paletteIndex[0:10], reserved[11:15], numPieces[16:31]}
// u32 bposeMatOffset

layout(std140, binding = 0) uniform UniformMatrixBuffer {
	mat4 screenView;
	mat4 screenProj;
	mat4 screenViewProj;

	mat4 cameraView;
	mat4 cameraProj;
	mat4 cameraViewProj;
	mat4 cameraBillboardView;

	mat4 cameraViewInv;
	mat4 cameraProjInv;
	mat4 cameraViewProjInv;

	mat4 shadowView;
	mat4 shadowProj;
	mat4 shadowViewProj;

	mat4 reflectionView;
	mat4 reflectionProj;
	mat4 reflectionViewProj;

	mat4 orthoProj01;

	// transforms for [0] := Draw, [1] := DrawInMiniMap, [2] := Lua DrawInMiniMap
	mat4 mmDrawView; //world to MM
	mat4 mmDrawProj; //world to MM
	mat4 mmDrawViewProj; //world to MM

	mat4 mmDrawIMMView; //heightmap to MM
	mat4 mmDrawIMMProj; //heightmap to MM
	mat4 mmDrawIMMViewProj; //heightmap to MM

	mat4 mmDrawDimView; //mm dims
	mat4 mmDrawDimProj; //mm dims
	mat4 mmDrawDimViewProj; //mm dims
};

layout(std140, binding = 1) uniform UniformParamsBuffer {
	vec3 rndVec3; //new every draw frame.
	uint renderCaps; //various render booleans

	vec4 timeInfo;     //gameFrame, drawSeconds, interpolated(unsynced)GameSeconds(synced), frameTimeOffset
	vec4 viewGeometry; //vsx, vsy, vpx, vpy
	vec4 mapSize;      //xz, xzPO2
	vec4 mapHeight;    //height minCur, maxCur, minInit, maxInit

	vec4 fogColor;  //fog color
	vec4 fogParams; //fog {start, end, 0.0, scale}

	vec4 sunDir;

	vec4 sunAmbientModel;
	vec4 sunAmbientMap;
	vec4 sunDiffuseModel;
	vec4 sunDiffuseMap;
	vec4 sunSpecularModel;
	vec4 sunSpecularMap;

	vec4 shadowDensity; // {ground, units, 0.0, 0.0}

	vec4 windInfo; // windx, windy, windz, windStrength
	vec2 mouseScreenPos; //x, y. Screen space.
	uint mouseStatus; // bits 0th to 32th: LMB, MMB, RMB, offscreen, mmbScroll, locked
	uint mouseUnused;
	vec4 mouseWorldPos; //x,y,z; w=0 -- offmap. Ignores water, doesn't ignore units/features under the mouse cursor

	vec4 teamColor[2048]; // [0..254] team colors, [255] reserved, [256..2047] custom palette
};

struct Transform {
	vec4 quat;
	vec4 trSc;
};

layout(std140, binding = 0) readonly buffer TransformBuffer {
	Transform transforms[];
};

uniform int cameraMode = 0;
uniform int matrixMode = 0;

uniform mat4 staticModelMatrix = mat4(1.0);

uniform vec4 clipPlane0 = vec4(0.0, 0.0, 0.0, 1.0); //upper construction clip plane
uniform vec4 clipPlane1 = vec4(0.0, 0.0, 0.0, 1.0); //lower construction clip plane
uniform vec4 clipPlane2 = vec4(0.0, 0.0, 0.0, 1.0); //water clip plane

uniform float teamColorAlpha = 1.0;

out Data {
	centroid vec4 uvCoord;
	vec4 teamCol;

	vec4 worldPos;
	vec3 worldNormal;

	// main light vector(s)
	vec3 worldCameraDir;
	// shadowPosition
	vec4 shadowVertexPos;
	// Auxilary
	float fogFactor;
};
out float gl_ClipDistance[3];

// KT1 hook: model tint (game-build: wreck darkening in the engine's own pass). The per-object uniforms (ModelUniformData,
// 128 bytes = 8 vec4, binding 1; set from Lua with gl.SetUnitBufferUniforms / gl.SetFeatureBufferUniforms). userDefined[12..14]
// is an rgb multiplier on the final colour when userDefined[15] > 0.5; otherwise the model draws untinted.
struct KT1ModelUniforms { vec4 v[8]; };
layout(std140, binding = 1) readonly buffer KT1ModelUniformBuffer { KT1ModelUniforms kt1Uni[]; };
flat out vec3 kt1Tint;
flat out float kt1Wreck; // KT1 hook: wreck look: userDefined[15] > 1.5 marks a unit wreck, 2 + faction; here 1 + faction, 0 not a wreck
out vec4 kt1ModelPlace; // KT1 hook: wreck look: xyz place in model space, w: y of the model-space normal
flat out float kt1Dissolve; // KT1 hook: 20-037 dissolve (SupComModelCutoff::WriteDissolve, userDefined[8])
flat out float kt1InWorld; // KT1 hook: underwater tint: 0 for previews and build icons, which stand nowhere
out vec2 kt1Build; // remaining fraction, height above the foundation in model space
flat out int kt1Look; // KT1 hook: build look (Core/UnitMaterial/BuildLook.h): 0 scaffold, 1 rises from the fire, 2 poured, 3 blocks, 4 framed
flat out vec2 kt1Block; // KT1 hook: build look 3: x < 0 not a cut mesh, else how far in its way; y how far cooled
flat out float kt1Tall; // KT1 hook: build look: the height kt1Build.y counts in, elmos
out vec3 kt1ShadowNrm; // KT1 hook: bug 11, the unit normal in shadow-map space, one elmo of xy = 1 (docs/fx/SHADOWS.md)
// KT1 hook: D06b uses worldNormal, worldCameraDir and shadowVertexPos from the shared model pass.

#line 1122

void TransformPlayerCam(vec4 worldPos) {
	gl_Position = cameraViewProj * worldPos;
}

void TransformPlayerReflCam(vec4 worldPos) {
	gl_Position = reflectionViewProj * worldPos;
}

void TransformPlayerCamStaticMat(vec4 worldPos) {
	gl_Position = cameraViewProj * worldPos;
}

uint GetUnpackedValue(uint packedValue, uint byteNum) {
	return (packedValue >> (8u * byteNum)) & 0xFFu;
}

// BEGIN TRS LIB

vec4 MultiplyQuat(vec4 a, vec4 b)
{
    return vec4(a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz), a.w * b.w - dot(a.xyz, b.xyz));
}

vec3 RotateByQuaternion(vec4 q, vec3 v) {
	return 2.0 * dot(q.xyz, v) * q.xyz + (q.w * q.w - dot(q.xyz, q.xyz)) * v + 2.0 * q.w * cross(q.xyz, v);
}

vec4 RotateByQuaternion(vec4 q, vec4 v) {
	return vec4(RotateByQuaternion(q, v.xyz), v.w);
}

vec4 InvertNormalizedQuaternion(vec4 q) {
	return vec4(-q.x, -q.y, -q.z, q.w);
}

vec3 ApplyTransform(Transform tra, vec3 v) {
	return RotateByQuaternion(tra.quat, v * tra.trSc.w) + tra.trSc.xyz;
}

vec4 ApplyTransform(Transform tra, vec4 v) {
	return vec4(RotateByQuaternion(tra.quat, v.xyz * tra.trSc.w) + tra.trSc.xyz * v.w, v.w);
}

Transform ApplyTransform(Transform parentTra, Transform childTra) {
	return Transform(
		MultiplyQuat(parentTra.quat, childTra.quat),
		vec4(
			parentTra.trSc.xyz + RotateByQuaternion(parentTra.quat, parentTra.trSc.w * childTra.trSc.xyz),
			parentTra.trSc.w * childTra.trSc.w
		)
	);
}

Transform InvertTransformAffine(Transform tra) {
	vec4 invR = InvertNormalizedQuaternion(tra.quat);
	float invS = 1.0 / tra.trSc.w;
	return Transform(
		invR,
		vec4(
			RotateByQuaternion(invR, -tra.trSc.xyz * invS),
			invS
		)
	);
}

mat4 TransformToMatrix(Transform tra) {
	float qxx = tra.quat.x * tra.quat.x;
	float qyy = tra.quat.y * tra.quat.y;
	float qzz = tra.quat.z * tra.quat.z;
	float qxz = tra.quat.x * tra.quat.z;
	float qxy = tra.quat.x * tra.quat.y;
	float qyz = tra.quat.y * tra.quat.z;
	float qrx = tra.quat.w * tra.quat.x;
	float qry = tra.quat.w * tra.quat.y;
	float qrz = tra.quat.w * tra.quat.z;

	mat3 rot = mat3(
		vec3(1.0 - 2.0 * (qyy + qzz), 2.0 * (qxy + qrz)      , 2.0 * (qxz - qry)      ),
		vec3(2.0 * (qxy - qrz)      , 1.0 - 2.0 * (qxx + qzz), 2.0 * (qyz + qrx)      ),
		vec3(2.0 * (qxz + qry)      , 2.0 * (qyz - qrx)      , 1.0 - 2.0 * (qxx + qyy))
	);

	rot *= tra.trSc.w;

	return mat4(
		vec4(rot[0]      , 0.0),
		vec4(rot[1]      , 0.0),
		vec4(rot[2]      , 0.0),
		vec4(tra.trSc.xyz, 1.0)
	);
}

vec4 SLerp(vec4 qa, vec4 qb, float t) {
	// Calculate angle between them.
	float cosHalfTheta = dot(qa, qb);

	// Every rotation can be represented by two quaternions: (++++) or (----)
	// avoid taking the longer way: choose one representation
	float s = sign(cosHalfTheta);
	qb *= s;
	cosHalfTheta *= s;
	// now cosHalfTheta is >= 0.0

	// if qa and qb (or -qb originally) represent ~ the same rotation
	if (cosHalfTheta >= (1.0 - 0.005))
		return normalize(mix(qa, qb, t));

	// Interpolation of orthogonal rotations (i.e. cosHalfTheta ~ 0)
	// does not require special handling, however this usually represents
	// "physically impossible" 180 degree turns with infinite speed so perhaps
	// it can be handled in the following (cuurently disabled) special way
	#if 0
	if (cosHalfTheta <= 0.005)
		return mix(qa, qb, step(0.5, t));
	#endif

	float halfTheta = acos(cosHalfTheta);

	// both should be divided by sinHalfTheta (calculation skipped),
	// but it makes no sense to do it due to follow up normalization
	float ratioA = sin((1.0 - t) * halfTheta);
	float ratioB = sin((      t) * halfTheta);

	// needs normalization because we skip the division by sinHalfTheta
	return normalize(qa * ratioA + qb * ratioB);
}

Transform Lerp(Transform t0, Transform t1, float a) {
	// generally good idea, otherwise extrapolation artifacts
	// will be nasty in some cases (e.g. fast rotation)
	a = clamp(a, 0.0, 1.0);
	return Transform(
		SLerp(t0.quat, t1.quat, a),
		mix(t0.trSc, t1.trSc, a)
	);
}

// END TRS LIB

void GetModelSpaceVertex(out vec4 msPosition, out vec3 msNormal)
{
	bool staticModel = (matrixMode == MATMODE_STATIC || matrixMode == MATMODE_ARRAY);

	vec4 piecePos = vec4(pos, 1.0);
	vec4 normal4 = vec4(normal, 0.0);

	uint bID0 = GetUnpackedValue(bonesInfo.x, 0u) + (GetUnpackedValue(bonesInfo.z, 0u) << 8u); //first boneID
	
	Transform tx;
	if (staticModel) {
		// pieces always come from the bind-pose block (instData.w). In ARRAY_MATMODE
		// instData.x is the per-instance world transform, not the bind pose; for static
		// model submits instData.x == instData.w anyway, so instData.w is correct for both.
		tx = transforms[instData.w + bID0];
	} else {
		// do interpolation
		tx = Lerp(
			transforms[instData.x + 2u * (1u + bID0) + 0u],
			transforms[instData.x + 2u * (1u + bID0) + 1u],
			timeInfo.w
		);
		//tx = transforms[instData.x + 2u * (1u + bID0) + 1u];
	}

	vec4 weights = vec4(
		float(GetUnpackedValue(bonesInfo.y, 0u)) / 255.0,
		float(GetUnpackedValue(bonesInfo.y, 1u)) / 255.0,
		float(GetUnpackedValue(bonesInfo.y, 2u)) / 255.0,
		float(GetUnpackedValue(bonesInfo.y, 3u)) / 255.0
	) * float(tx.trSc.w > 0.0);

	msPosition = ApplyTransform(tx, piecePos);
	msNormal   = ApplyTransform(tx, normal4).xyz;

	if (staticModel || weights[0] == 1.0)
		return;

	msPosition *= weights[0];
	msNormal   *= weights[0];

	Transform bposeTra = transforms[instData.w + bID0];

	// Vertex[ModelSpace,BoneX] = PieceMat[BoneX] * InverseBindPosMat[BoneX] * BindPosMat[Bone0] * Vertex[Bone0]
	for (uint bi = 1; bi < 3; ++bi) {
		uint bID = GetUnpackedValue(bonesInfo.x, bi) + (GetUnpackedValue(bonesInfo.z, bi) << 8u);

		if (bID == 0xFFFFu || weights[bi] == 0.0)
			continue;

		Transform bposeInvTra = InvertTransformAffine(transforms[instData.w + bID]);
		Transform boneTx = Lerp(
			transforms[instData.x + 2u * (1u + bID) + 0u],
			transforms[instData.x + 2u * (1u + bID) + 1u],
			timeInfo.w
		);

		// emulate boneTx * bposeInvTra * bposeTra * piecePos
		vec4 txPiecePos = ApplyTransform(ApplyTransform(boneTx, ApplyTransform(bposeInvTra, bposeTra)), piecePos);

		// emulate boneTx * bposeInvTra * bposeTra * normal
		vec3 txPieceNormal = ApplyTransform(ApplyTransform(boneTx, ApplyTransform(bposeInvTra, bposeTra)), normal4).xyz;

		msPosition += txPiecePos    * weights[bi];
		msNormal   += txPieceNormal * weights[bi];
	}
}

// KT1 hook: build look 3 (owner 2027-01-01; Core/UnitMaterial/BlockCut.h, Draw/UnitMaterial/BlockMesh.cpp): each block of a cut mesh
// comes up out of the ground around the site, turning, and sets itself in its place. T: the block's middle in the model, B: its turn,
// the model's reach and a mark no other mesh has. The model pass and the shadow pass hold the same lines.
// Returns x: how far in its way, 0 to 1; y: how far cooled since
vec2 kt1Blocks(inout vec4 p, inout vec3 n, float built, float tall) {
	const float WAY = 0.13;
	float since = built - B.x * (0.94 - WAY), k = clamp(since / WAY, 0.0, 1.0);
	if (since <= 0.0) { p.xyz = T; return vec2(0.0); } // all corners in one point: nothing is drawn
	if (k < 1.0) {
		float e = 1.0 - pow(1.0 - k, 2.2), r = fract(sin(dot(T, vec3(12.9898, 78.233, 37.719))) * 43758.5453);
		vec2 d = normalize(T.xz + vec2(r - 0.5, 0.01)) * B.y * (1.15 + 0.35 * fract(r * 7.3));
		vec3 mid = mix(mix(vec3(d.x, -1.5, d.y), vec3(d.x * 1.05, T.y + tall * 0.3, d.y * 1.05), e), mix(vec3(d.x * 1.05, T.y + tall * 0.3, d.y * 1.05), T, e), e);
		vec3 a = normalize(vec3(r - 0.5, 0.5, fract(r * 5.0) - 0.5));
		float w = (1.0 - e) * 3.5, c = cos(w), s = sin(w);
		vec3 q = (p.xyz - T) * mix(0.75, 1.0, e);
		p.xyz = mid + q * c + cross(a, q) * s + a * dot(a, q) * (1.0 - c);
		n = n * c + cross(a, n) * s + a * dot(a, n) * (1.0 - c);
	}
	return vec2(k, clamp((since - WAY) / 0.16, 0.0, 1.0));
}

void main(void)
{
	vec4 modelPos;
	vec3 modelNormal;
	GetModelSpaceVertex(modelPos, modelNormal);
	kt1ModelPlace = vec4(modelPos.xyz, modelNormal.y); // KT1 hook: wreck look
	kt1Block = vec2(-1.0, 0.0);
	if (B.z > 700.0 && matrixMode != MATMODE_STATIC && matrixMode != MATMODE_ARRAY) { // KT1 hook: build look 3: a cut mesh
		vec4 l = kt1Uni[instData.y].v[6];
		if (int(l.y * 0.5) == 3 && l.w > 0.0) kt1Block = kt1Blocks(modelPos, modelNormal, 7.0 - l.y, 1.0 / l.w);
	}

	if (matrixMode == MATMODE_ARRAY) {
		// static instanced: per-instance world transform read from the SSBO (no interpolation)
		Transform wtx = transforms[instData.x + 0u];
		worldPos = ApplyTransform(wtx, modelPos);
		wtx.trSc = vec4(0, 0, 0, 1); //nullify the translation part for the normal
		worldNormal = ApplyTransform(wtx, modelNormal);
	} else if (matrixMode == MATMODE_STATIC) {
		worldPos = staticModelMatrix * modelPos;
		worldNormal = mat3(staticModelMatrix) * modelNormal;
	} else { // MATMODE_NORMAL
		// do interpolation
		Transform tx = Lerp(
			transforms[instData.x + 0u],
			transforms[instData.x + 1u],
			timeInfo.w
		);

		worldPos = ApplyTransform(tx, modelPos);
		tx.trSc = vec4(0, 0, 0, 1); //nullify the transform part
		worldNormal = ApplyTransform(tx, modelNormal);
	}

	gl_ClipDistance[0] = dot(modelPos, clipPlane0); //upper construction clip plane
	gl_ClipDistance[1] = dot(modelPos, clipPlane1); //lower construction clip plane
	gl_ClipDistance[2] = dot(worldPos, clipPlane2); //water clip plane

	// Static previews and build icons have no live unit. Never borrow its fade, tint, scroll or build state.
	bool staticModel = matrixMode == MATMODE_STATIC || matrixMode == MATMODE_ARRAY;
	vec4 tint = staticModel ? vec4(0.0) : kt1Uni[instData.y].v[7];
	kt1Tint = tint.w > 0.5 ? tint.rgb : vec3(1.0);
	kt1Wreck = tint.w > 1.5 ? tint.w - 1.0 : 0.0;
	vec4 layer = staticModel ? vec4(0.0) : kt1Uni[instData.y].v[6];
	kt1Dissolve = layer.x;
	kt1InWorld = staticModel ? 0.0 : 1.0;
	kt1Look = layer.y > 1.0001 ? int(layer.y * 0.5) : 0;
	kt1Tall = layer.w > 0.0 ? 1.0 / layer.w : 1.0;
	kt1Build = vec2(layer.y - 2.0 * float(kt1Look), (kt1ModelPlace.y - layer.z) * layer.w);
	uint paletteIndex = instData.z & 0x07FFu; // mask 11 bits: 0..254 = team, 256..2047 = custom
	teamCol = teamColor[paletteIndex];
	teamCol.a = teamColorAlpha;

	uvCoord = uv;
	if (!staticModel) {
		vec4 s5 = kt1Uni[instData.y].v[5];
		uint b = GetUnpackedValue(bonesInfo.x, 0u) + (GetUnpackedValue(bonesInfo.z, 0u) << 8u);
		if (s5.x > 2.5) {   // belts on a strip of their own: the side's own lane, along u only (TreadScroll.h BeltShift)
			vec2 way = mix(kt1Uni[instData.y].v[4].xy, kt1Uni[instData.y].v[4].zw, clamp(timeInfo.w, 0.0, 1.0));
			if (b < 24u && ((uint(s5.y) >> b) & 1u) != 0u) uvCoord.x -= way.x;
			else if (b < 24u && ((uint(s5.z) >> b) & 1u) != 0u) uvCoord.x -= way.y;
		} else if (s5.x > 0.5 && (s5.x < 1.5 || (b < 24u && ((uint(s5.y) >> b) & 1u) != 0u)))
			uvCoord.xy += mix(kt1Uni[instData.y].v[4].xy, kt1Uni[instData.y].v[4].zw, clamp(timeInfo.w, 0.0, 1.0));
	}

	shadowVertexPos = shadowView * worldPos;
	shadowVertexPos.xy += vec2(0.5);  //no need for shadowParams anymore
	// KT1 hook (bug 11): the normal for the receiver's normal offset, scaled so its xy reads in elmos of the shadow map
	kt1ShadowNrm = mat3(shadowView) * normalize(worldNormal) / max(length(vec3(shadowView[0][0], shadowView[1][0], shadowView[2][0])), 1e-9);

	vec4 cameraPos = cameraViewInv * vec4(0, 0, 0, 1);
	if (cameraMode == 1) cameraPos.y = -cameraPos.y; // KT1 hook: the water's mirror image is seen from under the water plane
	worldCameraDir = cameraPos.xyz - worldPos.xyz; //from fragment to camera, world space, not normalized(!)

	#if (DEFERRED_MODE == 0)
		float fogDist = -(cameraView * worldPos).z;   // KT1 (RND-002 v7 R6): depth along the view direction, not the eye distance
		fogFactor = (fogParams.y - fogDist) * fogParams.w;
		fogFactor = max(clamp(fogFactor, 0.0, 1.0), 1.0 - fogParams.z);   // KT1: capped at fogParams.z, the sky fogCap
	#endif


	switch(cameraMode) {
		case  1: // water reflection
			TransformPlayerReflCam(worldPos);
			break;
		case  2: // water refraction
			TransformPlayerCam(worldPos);
			break;
		default: // player, (-1) static model, (0) normal rendering
			TransformPlayerCam(worldPos);
			break;
	};
}
