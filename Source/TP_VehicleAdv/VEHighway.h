#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VEHighway.generated.h"

class UStaticMesh;
class UStaticMeshComponent;
class ATP_VehicleAdvPawn;

/**
 * A single AI traffic vehicle that drives forward along the highway.
 * Tagged "Enemy" so the existing combat/collision system treats it as a hazard.
 */
UCLASS()
class AVETrafficCar : public AActor
{
	GENERATED_BODY()

public:
	AVETrafficCar();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void Init(float InSpeed, const FVector& InDirection, UStaticMesh* InBody);

	float GetSpeed() const { return Speed; }

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Body;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> WheelFL;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> WheelFR;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> WheelRL;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> WheelRR;

	float Speed = 1200.0f;
	FVector Direction = FVector::ForwardVector;
};

/**
 * Streams an endless straight highway ahead of the player and recycles it behind,
 * spawning traffic in lanes. Used as the endless-racer game mode's track manager.
 */
UCLASS()
class AVEHighway : public AActor
{
	GENERATED_BODY()

public:
	AVEHighway();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void LoadAssets();
	void BuildRoadAhead();
	void RecycleRoad();
	void SpawnTrafficAhead();
	void RecycleTraffic();

	UPROPERTY()
	TObjectPtr<UStaticMesh> RoadMesh;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CarBodyMesh;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> RoadSegments;

	UPROPERTY()
	TArray<TObjectPtr<AVETrafficCar>> Traffic;

	TWeakObjectPtr<ATP_VehicleAdvPawn> Player;
	FVector AxisOrigin = FVector::ZeroVector;
	float SegmentLength = 1000.0f;
	float NextSegmentX = 0.0f;
	float NextTrafficX = 6000.0f;
	int32 NextLane = 0;

	/** Number of road segments kept ahead of the player. */
	static constexpr int32 RoadAheadCount = 40;
	/** Number of road segments kept behind the player before recycling. */
	static constexpr int32 RoadBehindKeep = 6;
	/** Lane offsets (Y) in cm from the road centre. */
	static constexpr float LaneOffsets[4] = { -450.0f, -150.0f, 150.0f, 450.0f };
};
