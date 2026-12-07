#include "VEHighway.h"

#include "TP_VehicleAdvPawn.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	const TCHAR* RoadMeshPath = TEXT("/Game/VehicleTemplate/Meshes/SM_Track_10M.SM_Track_10M");
	const TCHAR* CarBodyPath = TEXT("/Game/Vehicles/SportsCar/SM_SportsCar.SM_SportsCar");
	const TCHAR* CarWheelPath = TEXT("/Game/Vehicles/SportsCar/SM_SportsCar_Wheel.SM_SportsCar_Wheel");
}

// ---------------------------------------------------------------------------
// AVETrafficCar
// ---------------------------------------------------------------------------

AVETrafficCar::AVETrafficCar()
{
	PrimaryActorTick.bCanEverTick = true;

	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	SetRootComponent(Body);
	Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Body->SetCollisionObjectType(ECC_WorldDynamic);
	Body->SetCollisionResponseToAllChannels(ECR_Block);

	WheelFL = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WheelFL"));
	WheelFR = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WheelFR"));
	WheelRL = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WheelRL"));
	WheelRR = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WheelRR"));
	for (UStaticMeshComponent* W : { WheelFL.Get(), WheelFR.Get(), WheelRL.Get(), WheelRR.Get() })
	{
		W->SetupAttachment(Body);
		W->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

void AVETrafficCar::BeginPlay()
{
	Super::BeginPlay();

	// Hazards are tagged so the player's combat/collision systems react to them.
	Tags.Add(FName(TEXT("Enemy")));
}

void AVETrafficCar::Init(float InSpeed, const FVector& InDirection, UStaticMesh* InBody)
{
	Speed = InSpeed;
	Direction = InDirection.GetSafeNormal();

	if (InBody && Body)
	{
		Body->SetStaticMesh(InBody);

		// Place the four wheels from the body mesh bounds so they sit on the road.
		UStaticMesh* WheelMesh = LoadObject<UStaticMesh>(nullptr, CarWheelPath);
		if (WheelMesh)
		{
			const FBox Box = InBody->GetBoundingBox();
			const FVector Size = Box.GetSize();
			const float WheelRadius = 32.0f;
			const float HalfW = Size.Y * 0.5f * 0.92f;
			const float FrontX = Size.X * 0.32f;
			const float BackX = -Size.X * 0.32f;
			const float WheelZ = Box.Min.Z + WheelRadius;

			const FVector Offsets[4] = {
				FVector(FrontX, -HalfW, WheelZ),
				FVector(FrontX, HalfW, WheelZ),
				FVector(BackX, -HalfW, WheelZ),
				FVector(BackX, HalfW, WheelZ)
			};
			UStaticMeshComponent* Wheels[4] = { WheelFL.Get(), WheelFR.Get(), WheelRL.Get(), WheelRR.Get() };
			for (int32 i = 0; i < 4; ++i)
			{
				Wheels[i]->SetStaticMesh(WheelMesh);
				Wheels[i]->SetRelativeLocation(Offsets[i]);
			}
		}
	}

	if (!Direction.IsNearlyZero())
	{
		SetActorRotation(Direction.Rotation());
	}
}

void AVETrafficCar::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AddActorWorldOffset(Direction * Speed * DeltaSeconds, false);
}

// ---------------------------------------------------------------------------
// AVEHighway
// ---------------------------------------------------------------------------

AVEHighway::AVEHighway()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AVEHighway::BeginPlay()
{
	Super::BeginPlay();

	LoadAssets();

	if (const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0))
	{
		Player = Cast<ATP_VehicleAdvPawn>(const_cast<APawn*>(Pawn));
		AxisOrigin = Pawn->GetActorLocation();
	}

	if (RoadMesh)
	{
		const FBox Box = RoadMesh->GetBoundingBox();
		const float MeshLength = Box.GetSize().X;
		if (MeshLength > 1.0f)
		{
			SegmentLength = MeshLength;
		}
	}

	NextSegmentX = AxisOrigin.X;
	BuildRoadAhead();
	SpawnTrafficAhead();
}

void AVEHighway::LoadAssets()
{
	RoadMesh = LoadObject<UStaticMesh>(nullptr, RoadMeshPath);
	CarBodyMesh = LoadObject<UStaticMesh>(nullptr, CarBodyPath);
}

void AVEHighway::BuildRoadAhead()
{
	if (!RoadMesh)
	{
		return;
	}

	const float PlayerX = Player.IsValid() ? Player->GetActorLocation().X : AxisOrigin.X;
	const float BuildUntil = PlayerX + RoadAheadCount * SegmentLength;

	// Also lay a little road behind the player start so the run does not begin on a gap.
	const float BuildFrom = AxisOrigin.X - RoadBehindKeep * SegmentLength;
	if (NextSegmentX < BuildFrom)
	{
		NextSegmentX = BuildFrom;
	}

	while (NextSegmentX < BuildUntil)
	{
		UStaticMeshComponent* Segment = NewObject<UStaticMeshComponent>(this);
		Segment->SetStaticMesh(RoadMesh);
		Segment->SetMobility(EComponentMobility::Movable);
		Segment->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Segment->SetCollisionObjectType(ECC_WorldStatic);
		Segment->SetCollisionResponseToAllChannels(ECR_Block);
		AddInstanceComponent(Segment);
		Segment->RegisterComponent();
		Segment->SetWorldLocation(FVector(NextSegmentX, AxisOrigin.Y, AxisOrigin.Z));

		RoadSegments.Add(Segment);
		NextSegmentX += SegmentLength;
	}
}

void AVEHighway::RecycleRoad()
{
	if (!Player.IsValid())
	{
		return;
	}

	const float KillBelowX = Player->GetActorLocation().X - RoadBehindKeep * SegmentLength;
	for (int32 i = RoadSegments.Num() - 1; i >= 0; --i)
	{
		UStaticMeshComponent* Segment = RoadSegments[i];
		if (Segment && Segment->GetComponentLocation().X < KillBelowX)
		{
			Segment->DestroyComponent();
			RoadSegments.RemoveAt(i);
		}
	}
}

void AVEHighway::SpawnTrafficAhead()
{
	if (!CarBodyMesh)
	{
		return;
	}

	const float PlayerX = Player.IsValid() ? Player->GetActorLocation().X : AxisOrigin.X;
	const float BuildUntil = PlayerX + RoadAheadCount * SegmentLength;

	while (NextTrafficX < BuildUntil)
	{
		const float LaneY = AxisOrigin.Y + LaneOffsets[NextLane % 4];
		NextLane++;

		const FVector SpawnLocation(NextTrafficX, LaneY, AxisOrigin.Z + 60.0f);
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		if (AVETrafficCar* Car = GetWorld()->SpawnActor<AVETrafficCar>(AVETrafficCar::StaticClass(), SpawnLocation, FRotator::ZeroRotator, Params))
		{
			// Traffic drives forward but slower than the player so it must be overtaken.
			const float CarSpeed = FMath::FRandRange(700.0f, 1500.0f);
			Car->Init(CarSpeed, FVector::ForwardVector, CarBodyMesh);
			Traffic.Add(Car);
		}

		NextTrafficX += FMath::FRandRange(4000.0f, 9000.0f);
	}
}

void AVEHighway::RecycleTraffic()
{
	if (!Player.IsValid())
	{
		return;
	}

	const float KillBelowX = Player->GetActorLocation().X - 12000.0f;
	for (int32 i = Traffic.Num() - 1; i >= 0; --i)
	{
		AVETrafficCar* Car = Traffic[i];
		if (!Car || Car->GetActorLocation().X < KillBelowX)
		{
			if (Car)
			{
				Car->Destroy();
			}
			Traffic.RemoveAt(i);
		}
	}
}

void AVEHighway::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!Player.IsValid())
	{
		if (const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0))
		{
			Player = Cast<ATP_VehicleAdvPawn>(const_cast<APawn*>(Pawn));
		}
		return;
	}

	BuildRoadAhead();
	RecycleRoad();
	SpawnTrafficAhead();
	RecycleTraffic();
}
