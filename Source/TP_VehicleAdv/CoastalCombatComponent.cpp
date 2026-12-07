#include "CoastalCombatComponent.h"

#include "ChaosWheeledVehicleMovementComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Kismet/GameplayStatics.h"
#include "TP_VehicleAdvPawn.h"

UCoastalCombatComponent::UCoastalCombatComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UCoastalCombatComponent::BeginPlay()
{
	Super::BeginPlay();

	VehiclePawn = Cast<ATP_VehicleAdvPawn>(GetOwner());
	LoadBestScore();
	RunState = ERunState::NotStarted;
	Score = 0;
	DistanceMeters = 0.0f;
	Coins = 0;
	if (AActor* Owner = GetOwner())
	{
		Owner->OnActorBeginOverlap.AddDynamic(this, &UCoastalCombatComponent::HandleOverlap);
		if (USkeletalMeshComponent* Mesh = VehiclePawn.IsValid() ? VehiclePawn->GetMesh() : nullptr)
		{
			Mesh->OnComponentHit.AddDynamic(this, &UCoastalCombatComponent::HandleHit);
		}
	}
}

void UCoastalCombatComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AActor* Owner = GetOwner())
	{
		Owner->OnActorBeginOverlap.RemoveDynamic(this, &UCoastalCombatComponent::HandleOverlap);
		if (USkeletalMeshComponent* Mesh = VehiclePawn.IsValid() ? VehiclePawn->GetMesh() : nullptr)
		{
			Mesh->OnComponentHit.RemoveDynamic(this, &UCoastalCombatComponent::HandleHit);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void UCoastalCombatComponent::TickComponent(
	float DeltaTime,
	ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	ATP_VehicleAdvPawn* Pawn = VehiclePawn.Get();
	if (!IsValid(Pawn) || !IsPlaying())
	{
		return;
	}

	UChaosWheeledVehicleMovementComponent* Movement = Pawn->GetChaosVehicleMovement();
	if (!Movement)
	{
		return;
	}

	if (bAutoAccelerate)
	{
		Pawn->DoThrottle(1.0f);
	}

	DistanceMeters += FMath::Max(0.0f, Movement->GetForwardSpeed()) * DeltaTime * 0.01f;
	Score = FMath::FloorToInt(DistanceMeters * 10.0f) + Coins * 250 + BonusScore;

	if (NitroDuration > 0.0f)
	{
		NitroDuration = FMath::Max(0.0f, NitroDuration - DeltaTime);
		if (USkeletalMeshComponent* Mesh = Pawn->GetMesh())
		{
			Mesh->AddForce(Pawn->GetActorForwardVector() * 900000.0f);
		}
	}
	else
	{
		Nitro = FMath::Min(100.0f, Nitro + DeltaTime * 2.0f);
	}
}

void UCoastalCombatComponent::FireWeapon()
{
	ATP_VehicleAdvPawn* Pawn = VehiclePawn.Get();
	if (!IsValid(Pawn) || !IsPlaying())
	{
		return;
	}

	const FVector Start = Pawn->GetActorLocation() + Pawn->GetActorForwardVector() * 250.0f + FVector::UpVector * 100.0f;
	const FVector End = Start + Pawn->GetActorForwardVector() * 80000.0f;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CoastalRocketTrace), true, Pawn);
	FHitResult Hit;

	if (GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, QueryParams)
		&& IsValid(Hit.GetActor())
		&& Hit.GetActor()->ActorHasTag(FName(TEXT("Enemy"))))
	{
		UGameplayStatics::ApplyDamage(Hit.GetActor(), 50.0f, GetOwner()->GetInstigatorController(), Pawn, nullptr);
		BonusScore += 50;
	}
}

void UCoastalCombatComponent::ActivateNitro()
{
	if (!VehiclePawn.IsValid() || !IsPlaying() || Nitro < 25.0f || NitroDuration > 0.0f)
	{
		return;
	}

	Nitro -= 25.0f;
	NitroDuration = 2.0f;
}

void UCoastalCombatComponent::StartRun()
{
	DistanceMeters = 0.0f;
	Score = 0;
	Coins = 0;
	BonusScore = 0;
	FinalScore = 0;
	Health = 100.0f;
	Nitro = 100.0f;
	NitroDuration = 0.0f;
	bGameOver = false;
	RunState = ERunState::Playing;

	if (ATP_VehicleAdvPawn* Pawn = VehiclePawn.Get())
	{
		Pawn->DoBrakeStop();
		Pawn->DoResetVehicle();
	}
}

void UCoastalCombatComponent::RestartRun()
{
	StartRun();
}

void UCoastalCombatComponent::HandleOverlap(AActor* OverlappedActor, AActor* OtherActor)
{
	if (!IsValid(OtherActor) || !OtherActor->ActorHasTag(FName(TEXT("Coin"))) || !IsPlaying())
	{
		return;
	}

	++Coins;
	++WalletCoins;
	OtherActor->Destroy();
}

void UCoastalCombatComponent::HandleHit(
	UPrimitiveComponent* HitComponent,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComponent,
	FVector NormalImpulse,
	const FHitResult& Hit)
{
	if (IsValid(OtherActor) && !OtherActor->ActorHasTag(FName(TEXT("Coin"))) && NormalImpulse.SizeSquared() > FMath::Square(450000.0f))
	{
		ApplyDamage(20.0f);
	}
}

void UCoastalCombatComponent::ApplyDamage(float Amount)
{
	if (!IsPlaying())
	{
		return;
	}

	Health = FMath::Max(0.0f, Health - Amount);
	if (Health <= 0.0f)
	{
		bGameOver = true;
		RunState = ERunState::GameOver;
		FinalScore = Score;
		if (FinalScore > BestScore)
		{
			BestScore = FinalScore;
			SaveBestScore();
		}
		if (ATP_VehicleAdvPawn* Pawn = VehiclePawn.Get())
		{
			Pawn->DoBrake(1.0f);
		}
	}
}

void UCoastalCombatComponent::LoadBestScore()
{
	const FString SlotName = TEXT("VictorExtremeSave");
	if (UGameplayStatics::DoesSaveGameExist(SlotName, 0))
	{
		if (const UVESaveGame* Save = Cast<UVESaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, 0)))
		{
			BestScore = Save->BestScore;
		}
	}
}

void UCoastalCombatComponent::SaveBestScore()
{
	const FString SlotName = TEXT("VictorExtremeSave");
	if (UVESaveGame* Save = Cast<UVESaveGame>(UGameplayStatics::CreateSaveGameObject(UVESaveGame::StaticClass())))
	{
		Save->BestScore = BestScore;
		UGameplayStatics::SaveGameToSlot(Save, SlotName, 0);
	}
}
