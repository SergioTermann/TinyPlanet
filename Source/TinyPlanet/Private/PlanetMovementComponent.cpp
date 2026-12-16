#include "PlanetMovementComponent.h"
#include "PlanetWorld.h"
#include "EngineUtils.h"

UPlanetMovementComponent::UPlanetMovementComponent()
{
	// Instant pitch/roll so the body always stands upright relative to the planet.
	RotationRate = FRotator(-1.f, 720.f, -1.f);
	bOrientRotationToMovement = true;
}

APlanetWorld* UPlanetMovementComponent::GetHomePlanet() const
{
	return APlanetWorld::FindMain(this);
}

bool UPlanetMovementComponent::IsOnSatellite() const
{
	return Planet.IsValid() && Planet->IsSatellite();
}

void UPlanetMovementComponent::BeginPlay()
{
	Super::BeginPlay();
	UpdatePlanetGravity();
}

void UPlanetMovementComponent::UpdatePlanetGravity()
{
	// Two planets: you fall towards whichever ground is nearer. Nothing changes while gravity is off
	// (riding the rocket), so you arrive still standing the way the rocket stood.
	if (UpdatedComponent && (MovementMode != MOVE_None || !Planet.IsValid()))
	{
		if (APlanetWorld* Near = APlanetWorld::FindNearest(this, UpdatedComponent->GetComponentLocation())) Planet = Near;
	}
	if (Planet.IsValid() && UpdatedComponent)
	{
		const FVector ToCenter = Planet->GetPlanetCenter() - UpdatedComponent->GetComponentLocation();
		if (!ToCenter.IsNearlyZero())
		{
			SetGravityDirection(ToCenter.GetSafeNormal());
		}
	}
}

void UPlanetMovementComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	UpdatePlanetGravity();
	PushDt = FMath::Clamp(DeltaTime, 1.f / 240.f, 1.f / 20.f);
	PushedThisFrame.Reset();
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
}

void UPlanetMovementComponent::ApplyImpactPhysicsForces(const FHitResult& Impact, const FVector& ImpactAcceleration, const FVector& ImpactVelocity)
{
	if (!bEnablePhysicsInteraction || !Impact.bBlockingHit) return;
	UPrimitiveComponent* C = Impact.GetComponent();
	if (!C || !C->IsSimulatingPhysics(Impact.BoneName) || PushedThisFrame.Contains(C)) return;

	// Push along the ground, away from the body
	const FVector Up = -GetGravityDirection();
	const FVector Dir = FVector::VectorPlaneProject(-Impact.ImpactNormal, Up).GetSafeNormal();
	if (Dir.IsNearlyZero()) return;   // standing on it or touching it from above: gravity already does that
	const FVector Moving = ImpactAcceleration.IsNearlyZero() ? ImpactVelocity : ImpactAcceleration.GetSafeNormal() * FMath::Max(ImpactVelocity.Size(), 150.f);
	const float Into = FVector::DotProduct(Moving, Dir);
	if (Into < 5.f) return;

	PushedThisFrame.Add(C);

	// Already against a wall or fixed furniture that way: leaning on it doesn't move it, and must not make it climb and flip
	{
		TArray<FHitResult> Hits;
		FComponentQueryParams Q(SCENE_QUERY_STAT(PlanetPushBlocked), GetOwner());
		Q.AddIgnoredComponent(C);
		const FVector From = C->GetComponentLocation() + Up * 2.f;
		GetWorld()->ComponentSweepMulti(Hits, C, From, From + Dir * 6.f, C->GetComponentQuat(), Q);
		for (const FHitResult& H : Hits)
		{
			const UPrimitiveComponent* O = H.GetComponent();
			if (H.bBlockingHit && !H.bStartPenetrating && FVector::DotProduct(H.ImpactNormal, Dir) < -0.5f && !(O && O->IsSimulatingPhysics())) return;
		}
	}

	const float BodyMass = FMath::Max(C->GetMass(), 0.05f);
	const float Want = FMath::Min(Into, PushSpeedFor(BodyMass));   // heavier = slower: you lean on it rather than kick it
	const float Have = FVector::DotProduct(C->GetPhysicsLinearVelocity(Impact.BoneName), Dir);
	const float Dv = FMath::Clamp(Want - Have, 0.f, PushForce / BodyMass * PushDt);
	if (Dv <= 0.f) return;

	// Through the centre of mass, so a shove slides things rather than flipping them from where the capsule touched
	C->AddImpulse(Dir * (Dv * BodyMass), Impact.BoneName);
}

bool UPlanetMovementComponent::IsWalkable(const FHitResult& Hit) const
{
	const UPrimitiveComponent* C = Hit.GetComponent();
	if (C && C->IsSimulatingPhysics(Hit.BoneName) && C->GetMass() < MinStandMass) return false;
	return Super::IsWalkable(Hit);
}
