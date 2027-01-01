// phys_jolt.cpp: thin wrapper around Jolt Physics, see phys_jolt.h
#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayerInterfaceTable.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterTable.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterTable.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Collision/GroupFilterTable.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "phys_jolt.h"

JPH_SUPPRESS_WARNINGS
using namespace JPH;

// Jolt is tuned for meters
static const float TO_M = 1.0f / 40.0f;
static const float TO_HL = 40.0f;

static inline Vec3 In( const float *v ) { return Vec3( v[0], v[1], v[2] ) * TO_M; }
static inline void Out( Vec3Arg in, float *v ) { v[0] = in.GetX() * TO_HL; v[1] = in.GetY() * TO_HL; v[2] = in.GetZ() * TO_HL; }

// the same rotation as Matrix4x4_CreateFromEntity in the engine
static Quat InAngles( const float *a )
{
	return ( Quat::sRotation( Vec3::sAxisZ(), DegreesToRadians( a[1] ))
		* Quat::sRotation( Vec3::sAxisY(), DegreesToRadians( a[0] ))
		* Quat::sRotation( Vec3::sAxisX(), DegreesToRadians( a[2] ))).Normalized();
}

static void OutAngles( QuatArg q, float *a )
{
	const Vec3 x = q.RotateAxisX(), y = q.RotateAxisY(), z = q.RotateAxisZ();
	const float sp = Clamp( -x.GetZ(), -1.0f, 1.0f );

	a[0] = RadiansToDegrees( asinf( sp ));
	if( fabsf( sp ) < 0.99999f )
	{
		a[1] = RadiansToDegrees( atan2f( x.GetY(), x.GetX() ));
		a[2] = RadiansToDegrees( atan2f( y.GetZ(), z.GetZ() ));
	}
	else
	{
		// looking straight up or down, only one of the other angles matters
		a[1] = RadiansToDegrees( atan2f( -y.GetX(), y.GetY() ));
		a[2] = 0.0f;
	}
}

struct group_t
{
	bool                     used = false;
	Ref<GroupFilterTable>    filter;
	std::vector<BodyID>      parts;
	std::vector<Ref<Constraint>> joints;
};

struct physics_t : public ContactListener
{
	std::vector<group_t>                groups;
	BroadPhaseLayerInterfaceTable       bp;
	ObjectLayerPairFilterTable          pairs;
	ObjectVsBroadPhaseLayerFilterTable *bpfilter;
	PhysicsSystem                       system;
	TempAllocatorImplWithMallocFallback temp;
	JobSystemSingleThreaded             jobs;

	std::unordered_map<uint32, Vec3>    surfacevel;
	std::vector<std::pair<int, int>>    ignored;
	std::vector<pjcontact_t>            contacts;

	physics_t() : bp( PJ_KINDS, 2 ), pairs( PJ_KINDS ), bpfilter( nullptr ), temp( 8 * 1024 * 1024 ), jobs( cMaxPhysicsJobs )
	{
		for( int i = 0; i < PJ_KINDS; i++ )
			bp.MapObjectToBroadPhaseLayer( (ObjectLayer)i, BroadPhaseLayer( i == PJ_WORLD ? 0 : 1 ));

		for( int i = 0; i < PJ_KINDS; i++ )
		{
			pairs.EnableCollision( (ObjectLayer)i, PJ_OBJECT );
			if( i != PJ_CHARACTER )
				pairs.EnableCollision( (ObjectLayer)i, PJ_DEBRIS );
		}

		bpfilter = new ObjectVsBroadPhaseLayerFilterTable( bp, 2, pairs, PJ_KINDS );
		system.Init( 8192, 0, 16384, 8192, bp, *bpfilter, pairs );
		system.SetContactListener( this );

		PhysicsSettings settings = system.GetPhysicsSettings();
		settings.mPenetrationSlop = 0.005f;
		settings.mSpeculativeContactDistance = 0.01f;
		system.SetPhysicsSettings( settings );
	}

	~physics_t() { delete bpfilter; }

	ValidateResult OnContactValidate( const Body &b1, const Body &b2, RVec3Arg, const CollideShapeResult & ) override
	{
		const int u1 = (int)b1.GetUserData(), u2 = (int)b2.GetUserData();

		for( const auto &p : ignored )
		{
			if(( p.first == u1 && p.second == u2 ) || ( p.first == u2 && p.second == u1 ))
				return ValidateResult::RejectAllContactsForThisBodyPair;
		}
		return ValidateResult::AcceptAllContactsForThisBodyPair;
	}

	void Contact( const Body &b1, const Body &b2, const ContactManifold &m, ContactSettings &settings, bool added )
	{
		if( !surfacevel.empty() )
		{
			auto s1 = surfacevel.find( b1.GetID().GetIndexAndSequenceNumber() ), s2 = surfacevel.find( b2.GetID().GetIndexAndSequenceNumber() );
			Vec3 v = Vec3::sZero();
			if( s2 != surfacevel.end() ) v += s2->second;
			if( s1 != surfacevel.end() ) v -= s1->second;
			settings.mRelativeLinearSurfaceVelocity = v;
		}

		float speed = 0.0f;
		if( added )
		{
			const RVec3 p = m.GetWorldSpaceContactPointOn1( 0 );
			speed = ( b1.GetPointVelocity( p ) - b2.GetPointVelocity( p )).Dot( m.mWorldSpaceNormal ) * TO_HL;
		}

		const float depth = m.mPenetrationDepth * TO_HL;
		if(( speed > 40.0f || depth > 2.0f ) && contacts.size() < 256 )
			contacts.push_back( { (int)b1.GetUserData(), (int)b2.GetUserData(), speed, depth } );
	}

	void OnContactAdded( const Body &b1, const Body &b2, const ContactManifold &m, ContactSettings &s ) override { Contact( b1, b2, m, s, true ); }
	void OnContactPersisted( const Body &b1, const Body &b2, const ContactManifold &m, ContactSettings &s ) override { Contact( b1, b2, m, s, false ); }

	BodyInterface &Bodies() { return system.GetBodyInterfaceNoLock(); }
};

static physics_t *g_phys = nullptr;

bool PJ_Init( void )
{
	if( g_phys )
		return true;

	if( !Factory::sInstance )
	{
		RegisterDefaultAllocator();
		Factory::sInstance = new Factory();
		RegisterTypes();
	}

	g_phys = new physics_t;
	return true;
}

void PJ_Shutdown( void )
{
	delete g_phys;
	g_phys = nullptr;

	if( Factory::sInstance )
	{
		UnregisterTypes();
		delete Factory::sInstance;
		Factory::sInstance = nullptr;
	}
}

void PJ_SetGravity( float gravity )
{
	g_phys->system.SetGravity( Vec3( 0, 0, -gravity * TO_M ));
}

static pjbody_t AddBody( pjkind_t kind, int user, const Shape *shape, const float *pos, const float *ang, float mass )
{
	const EMotionType motion = kind == PJ_WORLD ? EMotionType::Static : kind == PJ_OBJECT ? EMotionType::Dynamic : EMotionType::Kinematic;
	BodyCreationSettings s( shape, RVec3( In( pos )), InAngles( ang ), motion, (ObjectLayer)kind );

	s.mUserData = (uint64)user;
	s.mRestitution = 0.0f;

	if( kind == PJ_OBJECT )
	{
		s.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
		s.mMassPropertiesOverride.mMass = mass;
		s.mMotionQuality = EMotionQuality::LinearCast;
		s.mEnhancedInternalEdgeRemoval = true;
		s.mFriction = 0.6f;
		s.mRestitution = 0.1f;
		s.mLinearDamping = 0.05f;
		s.mAngularDamping = 0.3f;
		s.mMaxAngularVelocity = 15.0f;
	}
	else
	{
		// meshes have no mass to calculate, and these are never moved by forces anyway
		s.mOverrideMassProperties = EOverrideMassProperties::MassAndInertiaProvided;
		s.mMassPropertiesOverride.mMass = 1000.0f;
		s.mMassPropertiesOverride.mInertia = Mat44::sScale( 1000.0f );
		s.mFriction = kind == PJ_CHARACTER ? 0.1f : 0.7f;
	}

	BodyID id = g_phys->Bodies().CreateAndAddBody( s, kind == PJ_OBJECT ? EActivation::Activate : EActivation::DontActivate );
	return id.IsInvalid() ? PJ_NONE : id.GetIndexAndSequenceNumber();
}

pjbody_t PJ_CreateMesh( pjkind_t kind, int user, const float *tris, int numtris, const float *pos, const float *ang )
{
	TriangleList list;

	list.reserve( numtris );
	for( int i = 0; i < numtris; i++, tris += 9 )
		list.push_back( Triangle( In( tris ), In( tris + 3 ), In( tris + 6 )));

	MeshShapeSettings settings( list );
	settings.SetEmbedded();
	settings.Sanitize();
	if( settings.mIndexedTriangles.empty() )
		return PJ_NONE;

	ShapeSettings::ShapeResult shape = settings.Create();
	return shape.HasError() ? PJ_NONE : AddBody( kind, user, shape.Get(), pos, ang, 0.0f );
}

pjbody_t PJ_CreateHull( pjkind_t kind, int user, const float *points, int numpoints, const float *pos, const float *ang, float mass )
{
	Array<Vec3> list;

	list.reserve( numpoints );
	for( int i = 0; i < numpoints; i++, points += 3 )
		list.push_back( In( points ));

	// a tiny radius keeps corners sharp, so the hull matches what is drawn
	ConvexHullShapeSettings settings( list, 0.005f );
	settings.SetEmbedded();

	ShapeSettings::ShapeResult shape = settings.Create();
	return shape.HasError() ? PJ_NONE : AddBody( kind, user, shape.Get(), pos, ang, mass );
}

void PJ_Remove( pjbody_t body )
{
	const BodyID id( body );
	g_phys->surfacevel.erase( body );
	g_phys->Bodies().RemoveBody( id );
	g_phys->Bodies().DestroyBody( id );
}

void PJ_Move( pjbody_t body, const float *pos, const float *ang, float dt )
{
	g_phys->Bodies().MoveKinematic( BodyID( body ), RVec3( In( pos )), InAngles( ang ), dt );
}

void PJ_Teleport( pjbody_t body, const float *pos, const float *ang )
{
	g_phys->Bodies().SetPositionAndRotation( BodyID( body ), RVec3( In( pos )), InAngles( ang ), EActivation::Activate );
}

void PJ_SetSurfaceVelocity( pjbody_t body, const float *vel )
{
	const Vec3 v = In( vel );

	if( v.IsNearZero() )
		g_phys->surfacevel.erase( body );
	else
		g_phys->surfacevel[body] = v;
}

void PJ_Get( pjbody_t body, float *pos, float *ang, float *vel, float *angvel )
{
	BodyInterface &b = g_phys->Bodies();
	const BodyID id( body );
	RVec3 p;
	Quat  q;

	b.GetPositionAndRotation( id, p, q );
	Out( Vec3( p ), pos );
	OutAngles( q, ang );
	Out( b.GetLinearVelocity( id ), vel );

	const Vec3 w = b.GetAngularVelocity( id );
	angvel[0] = w.GetX(); angvel[1] = w.GetY(); angvel[2] = w.GetZ();
}

void PJ_GetCenter( pjbody_t body, float *center )
{
	Out( Vec3( g_phys->Bodies().GetCenterOfMassPosition( BodyID( body ))), center );
}

void PJ_SetVelocity( pjbody_t body, const float *vel )
{
	g_phys->Bodies().SetLinearVelocity( BodyID( body ), In( vel ));
}

void PJ_SetAngularVelocity( pjbody_t body, const float *w )
{
	g_phys->Bodies().SetAngularVelocity( BodyID( body ), Vec3( w[0], w[1], w[2] ));
}

void PJ_Impulse( pjbody_t body, const float *impulse, const float *point )
{
	if( point )
		g_phys->Bodies().AddImpulse( BodyID( body ), In( impulse ), RVec3( In( point )));
	else
		g_phys->Bodies().AddImpulse( BodyID( body ), In( impulse ));
}

void PJ_Push( pjbody_t body, const float *impulse, const float *point )
{
	BodyInterface &b = g_phys->Bodies();
	const BodyID id( body );
	const Vec3 j = In( impulse );
	const Vec3 r = In( point ) - Vec3( b.GetCenterOfMassPosition( id ));

	b.AddImpulse( id, j );
	b.AddAngularImpulse( id, Vec3( 0, 0, r.Cross( j ).GetZ() ));
}

void PJ_Damp( pjbody_t body, float linear, float angular )
{
	BodyInterface &b = g_phys->Bodies();
	const BodyID id( body );

	b.SetLinearVelocity( id, b.GetLinearVelocity( id ) * linear );
	b.SetAngularVelocity( id, b.GetAngularVelocity( id ) * angular );
}

void PJ_TurnTowards( pjbody_t body, const float *ang, float rate, float maxspeed )
{
	BodyInterface &b = g_phys->Bodies();
	const BodyID id( body );
	Quat diff = InAngles( ang ) * b.GetRotation( id ).Conjugated();
	Vec3 axis;
	float angle;

	diff.EnsureWPositive().GetAxisAngle( axis, angle );
	b.SetAngularVelocity( id, axis * std::min( angle * rate, maxspeed ));
}

void PJ_SetHeld( pjbody_t body, bool held )
{
	g_phys->Bodies().SetGravityFactor( BodyID( body ), held ? 0.0f : 1.0f );
	g_phys->Bodies().SetRestitution( BodyID( body ), held ? 0.0f : 0.1f );
	g_phys->Bodies().SetFriction( BodyID( body ), held ? 0.1f : 0.6f );
	g_phys->Bodies().ActivateBody( BodyID( body ));
}

bool PJ_IsActive( pjbody_t body ) { return g_phys->Bodies().IsActive( BodyID( body )); }
void PJ_Activate( pjbody_t body ) { g_phys->Bodies().ActivateBody( BodyID( body )); }

void PJ_ActivateBox( const float *mins, const float *maxs )
{
	g_phys->Bodies().ActivateBodiesInAABox( AABox( In( mins ), In( maxs )), { }, SpecifiedObjectLayerFilter( PJ_OBJECT ));
	g_phys->Bodies().ActivateBodiesInAABox( AABox( In( mins ), In( maxs )), { }, SpecifiedObjectLayerFilter( PJ_DEBRIS ));
}

static inline Quat InQuat( const float *q ) { return Quat( q[0], q[1], q[2], q[3] ).Normalized(); }

int PJ_CreateGroup( void )
{
	size_t i;

	for( i = 0; i < g_phys->groups.size() && g_phys->groups[i].used; i++ );
	if( i == g_phys->groups.size() )
		g_phys->groups.emplace_back();

	g_phys->groups[i].used = true;
	g_phys->groups[i].filter = new GroupFilterTable( 32 );
	return (int)i;
}

void PJ_RemoveGroup( int group )
{
	group_t &g = g_phys->groups[group];

	for( auto &j : g.joints )
		g_phys->system.RemoveConstraint( j );
	for( const BodyID &id : g.parts )
	{
		g_phys->Bodies().RemoveBody( id );
		g_phys->Bodies().DestroyBody( id );
	}
	g = group_t();
}

pjbody_t PJ_CreatePart( int group, int user, const float *hulls, const int *counts, int numhulls, const float *pos, const float *quat, float mass )
{
	StaticCompoundShapeSettings compound;
	RefConst<Shape> shape;

	compound.SetEmbedded();
	for( int h = 0; h < numhulls; h++ )
	{
		Array<Vec3> list;

		list.reserve( counts[h] );
		for( int i = 0; i < counts[h]; i++, hulls += 3 )
			list.push_back( In( hulls ));

		ConvexHullShapeSettings settings( list, 0.015f );
		settings.SetEmbedded();
		ShapeSettings::ShapeResult res = settings.Create();
		if( res.HasError() )
			return PJ_NONE;
		shape = res.Get();
		compound.AddShape( Vec3::sZero(), Quat::sIdentity(), shape );
	}

	if( numhulls > 1 )
	{
		ShapeSettings::ShapeResult res = compound.Create();
		if( res.HasError() )
			return PJ_NONE;
		shape = res.Get();
	}
	if( !shape )
		return PJ_NONE;

	BodyCreationSettings s( shape, RVec3( In( pos )), InQuat( quat ), EMotionType::Dynamic, (ObjectLayer)PJ_DEBRIS );
	s.mUserData = (uint64)user;
	s.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
	s.mMassPropertiesOverride.mMass = mass;
	s.mMotionQuality = EMotionQuality::LinearCast;
	s.mFriction = group >= 0 ? 0.8f : 0.6f;
	s.mRestitution = group >= 0 ? 0.0f : 0.25f;
	s.mLinearDamping = 0.05f;
	s.mAngularDamping = group >= 0 ? 0.6f : 0.2f;
	s.mMaxAngularVelocity = group >= 0 ? 20.0f : 25.0f;
	s.mMaxLinearVelocity = 50.0f;

	if( group >= 0 )
	{
		group_t &g = g_phys->groups[group];

		// thin limbs on heavy bodies are hard to solve
		s.mInertiaMultiplier = 2.0f;
		s.mNumVelocityStepsOverride = 14;
		s.mNumPositionStepsOverride = 4;
		s.mCollisionGroup = CollisionGroup( g.filter, (CollisionGroup::GroupID)group, (CollisionGroup::SubGroupID)g.parts.size() );
	}

	BodyID id = g_phys->Bodies().CreateAndAddBody( s, EActivation::Activate );
	if( id.IsInvalid() )
		return PJ_NONE;
	if( group >= 0 )
		g_phys->groups[group].parts.push_back( id );
	return id.GetIndexAndSequenceNumber();
}

void PJ_NoCollide( int group, int part1, int part2 )
{
	if( part1 != part2 )
		g_phys->groups[group].filter->DisableCollision( part1, part2 );
}

void PJ_Join( int group, int parent, int child, const float *neutral, const float *twist, const float *swing, float maxtwist, float maxswing, float maxside, float friction )
{
	group_t &g = g_phys->groups[group];
	const BodyLockInterface &l = g_phys->system.GetBodyLockInterfaceNoLock();
	Body *b1 = l.TryGetBody( g.parts[parent] ), *b2 = l.TryGetBody( g.parts[child] );
	const Vec3 t( twist[0], twist[1], twist[2] ), w( swing[0], swing[1], swing[2] ), side = t.Cross( w ).Normalized();
	const Quat n = InQuat( neutral );

	if( !b1 || !b2 )
		return;

	SwingTwistConstraintSettings s;
	s.mSpace = EConstraintSpace::LocalToBodyCOM;
	s.mSwingType = ESwingType::Pyramid;
	s.mPosition1 = b1->GetInverseCenterOfMassTransform() * b2->GetPosition();
	s.mPosition2 = -b2->GetShape()->GetCenterOfMass();
	s.mTwistAxis1 = n * t;
	s.mPlaneAxis1 = n * side;
	s.mTwistAxis2 = t;
	s.mPlaneAxis2 = side;
	// Jolt: the plane angle limits turning around the normal axis, which is the main swing here
	s.mPlaneHalfConeAngle = maxswing;
	s.mNormalHalfConeAngle = maxside;
	s.mTwistMinAngle = -maxtwist;
	s.mTwistMaxAngle = maxtwist;
	s.mMaxFrictionTorque = friction;
	s.mNumVelocityStepsOverride = 14;
	s.mNumPositionStepsOverride = 4;

	Ref<Constraint> c = s.Create( *b1, *b2 );
	g_phys->system.AddConstraint( c );
	g.joints.push_back( c );
}

void PJ_GetQuat( pjbody_t body, float *pos, float *quat )
{
	RVec3 p;
	Quat q;

	g_phys->Bodies().GetPositionAndRotation( BodyID( body ), p, q );
	Out( Vec3( p ), pos );
	quat[0] = q.GetX(); quat[1] = q.GetY(); quat[2] = q.GetZ(); quat[3] = q.GetW();
}

void PJ_SetQuat( pjbody_t body, const float *pos, const float *quat )
{
	g_phys->Bodies().SetPositionAndRotation( BodyID( body ), RVec3( In( pos )), InQuat( quat ), EActivation::DontActivate );
	g_phys->Bodies().SetLinearAndAngularVelocity( BodyID( body ), Vec3::sZero(), Vec3::sZero() );
}

void PJ_GetVelocity( pjbody_t body, float *vel, float *angvel )
{
	Vec3 v, w;

	g_phys->Bodies().GetLinearAndAngularVelocity( BodyID( body ), v, w );
	Out( v, vel );
	angvel[0] = w.GetX(); angvel[1] = w.GetY(); angvel[2] = w.GetZ();
}

void PJ_GetBounds( pjbody_t body, float *mins, float *maxs )
{
	const Body *b = g_phys->system.GetBodyLockInterfaceNoLock().TryGetBody( BodyID( body ));
	const AABox box = b->GetWorldSpaceBounds();

	Out( box.mMin, mins );
	Out( box.mMax, maxs );
}

void PJ_Sleep( pjbody_t body ) { g_phys->Bodies().DeactivateBody( BodyID( body )); }

bool PJ_Ray( pjbody_t body, const float *start, const float *end, float *fraction, float *normal )
{
	const Body *b = g_phys->system.GetBodyLockInterfaceNoLock().TryGetBody( BodyID( body ));
	const RRayCast ray( RVec3( In( start )), In( end ) - In( start ));
	RayCastResult hit;

	if( !b || !b->GetTransformedShape().CastRay( ray, hit ))
		return false;

	const Vec3 n = b->GetWorldSpaceSurfaceNormal( hit.mSubShapeID2, ray.GetPointOnRay( hit.mFraction ));
	*fraction = hit.mFraction;
	normal[0] = n.GetX(); normal[1] = n.GetY(); normal[2] = n.GetZ();
	return true;
}

void PJ_ClearIgnored( void ) { g_phys->ignored.clear(); }
void PJ_Ignore( int user1, int user2 ) { g_phys->ignored.push_back( { user1, user2 } ); }

void PJ_Step( float dt )
{
	g_phys->system.Update( dt, 1, &g_phys->temp, &g_phys->jobs );
}

int PJ_GetContacts( const pjcontact_t **contacts )
{
	*contacts = g_phys->contacts.data();
	return (int)g_phys->contacts.size();
}

void PJ_ClearContacts( void ) { g_phys->contacts.clear(); }
