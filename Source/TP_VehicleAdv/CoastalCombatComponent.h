#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/SaveGame.h"
#include "CoastalCombatComponent.generated.h"

class ATP_VehicleAdvPawn;
class UPrimitiveComponent;

UENUM(BlueprintType)
enum class ERunState : uint8
{
	NotStarted,
	Playing,
	GameOver
};

UCLASS()
class UVESaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY()
	int32 BestScore = 0;
};

UCLASS(ClassGroup=(CoastalCombat), meta=(BlueprintSpawnableComponent))
class UCoastalCombatComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCoastalCombatComponent();

	UPROPERTY(BlueprintReadOnly, Category="Run")
	float DistanceMeters = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category="Run")
	int32 Score = 0;

	UPROPERTY(BlueprintReadOnly, Category="Run")
	int32 Coins = 0;

	UPROPERTY(BlueprintReadOnly, Category="Run")
	int32 WalletCoins = 2340;

	UPROPERTY(BlueprintReadOnly, Category="Run")
	int32 Gems = 45;

	UPROPERTY(BlueprintReadOnly, Category="Run")
	float Health = 100.0f;

	UPROPERTY(BlueprintReadOnly, Category="Run")
	float Nitro = 100.0f;

	UPROPERTY(BlueprintReadOnly, Category="Run")
	bool bGameOver = false;

	UPROPERTY(BlueprintReadOnly, Category="Run")
	ERunState RunState = ERunState::NotStarted;

	UPROPERTY(BlueprintReadOnly, Category="Run")
	int32 BestScore = 0;

	UPROPERTY(BlueprintReadOnly, Category="Run")
	int32 FinalScore = 0;

	UFUNCTION(BlueprintCallable, Category="Run")
	void StartRun();

	UFUNCTION(BlueprintCallable, Category="Run")
	bool IsPlaying() const { return RunState == ERunState::Playing; }

	UFUNCTION(BlueprintCallable, Category="Combat")
	void FireWeapon();

	UFUNCTION(BlueprintCallable, Category="Combat")
	void ActivateNitro();

	UFUNCTION(BlueprintCallable, Category="Run")
	void RestartRun();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UFUNCTION()
	void HandleOverlap(
		AActor* OverlappedActor,
		AActor* OtherActor);

	UFUNCTION()
	void HandleHit(
		UPrimitiveComponent* HitComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComponent,
		FVector NormalImpulse,
		const FHitResult& Hit);

	void ApplyDamage(float Amount);

	void LoadBestScore();
	void SaveBestScore();

	TWeakObjectPtr<ATP_VehicleAdvPawn> VehiclePawn;
	float NitroDuration = 0.0f;
	int32 BonusScore = 0;
	bool bAutoAccelerate = true;
};
