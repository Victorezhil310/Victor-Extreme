// Copyright Epic Games, Inc. All Rights Reserved.


#include "TP_VehicleAdvPlayerController.h"
#include "TP_VehicleAdvPawn.h"
#include "TP_VehicleAdvUI.h"
#include "CoastalCombatComponent.h"
#include "CoastalCombatHUD.h"
#include "EnhancedInputSubsystems.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Blueprint/UserWidget.h"
#include "TP_VehicleAdv.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/PlayerStart.h"
#include "InputCoreTypes.h"
#include "Widgets/Input/SVirtualJoystick.h"

void ATP_VehicleAdvPlayerController::BeginPlay()
{
	Super::BeginPlay();
	
	// ensure we're attached to the vehicle pawn so that World Partition streaming works correctly
	bAttachToPawn = true;

	if (IsLocalPlayerController())
	{
		CombatHUD = CreateWidget<UCoastalCombatHUD>(this, UCoastalCombatHUD::StaticClass());
		if (CombatHUD)
		{
			CombatHUD->AddToPlayerScreen(10);
		}
		bShowMouseCursor = false;
	}
}

void ATP_VehicleAdvPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	InputComponent->BindKey(EKeys::F, IE_Pressed, this, &ATP_VehicleAdvPlayerController::FireWeapon);
	InputComponent->BindKey(EKeys::LeftShift, IE_Pressed, this, &ATP_VehicleAdvPlayerController::ActivateNitro);

	// These must keep working while the game is paused (set immediately; the returned reference is
	// only valid until the next BindKey call).
	InputComponent->BindKey(EKeys::P, IE_Pressed, this, &ATP_VehicleAdvPlayerController::TogglePause).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::R, IE_Pressed, this, &ATP_VehicleAdvPlayerController::RestartRace).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &ATP_VehicleAdvPlayerController::StartRun).bExecuteWhenPaused = true;
	
	// only add IMCs for local player controllers
	if (IsLocalPlayerController())
	{
		// Add Input Mapping Contexts
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
		{
			for (UInputMappingContext* CurrentContext : DefaultMappingContexts)
			{
				Subsystem->AddMappingContext(CurrentContext, 0);
			}

			// only add these IMCs if we're not using mobile touch input
			if (!ShouldUseTouchControls())
			{
				for (UInputMappingContext* CurrentContext : MobileExcludedMappingContexts)
				{
					Subsystem->AddMappingContext(CurrentContext, 0);
				}
			}

			if (bUseSteeringWheelControls)
			{
				Subsystem->AddMappingContext(SteeringWheelInputMappingContext, 0);
			}
		}
	}

}

void ATP_VehicleAdvPlayerController::Tick(float Delta)
{
	Super::Tick(Delta);

	if (IsValid(VehiclePawn) && IsValid(VehicleUI))
	{
		VehicleUI->UpdateSpeed(VehiclePawn->GetChaosVehicleMovement()->GetForwardSpeed());
		VehicleUI->UpdateGear(VehiclePawn->GetChaosVehicleMovement()->GetCurrentGear());
	}
}

void ATP_VehicleAdvPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	// get a pointer to the controlled vehicle pawn
	VehiclePawn = CastChecked<ATP_VehicleAdvPawn>(InPawn);

	if (!VehiclePawn->FindComponentByClass<UCoastalCombatComponent>())
	{
		UCoastalCombatComponent* CombatComponent = NewObject<UCoastalCombatComponent>(VehiclePawn);
		CombatComponent->RegisterComponent();
	}

	// subscribe to the pawn's OnDestroyed delegate
	VehiclePawn->OnDestroyed.AddDynamic(this, &ATP_VehicleAdvPlayerController::OnPawnDestroyed);
}

void ATP_VehicleAdvPlayerController::FireWeapon()
{
	if (UCoastalCombatComponent* Combat = GetPawn() ? GetPawn()->FindComponentByClass<UCoastalCombatComponent>() : nullptr)
	{
		Combat->FireWeapon();
	}
}

void ATP_VehicleAdvPlayerController::StartRun()
{
	if (UCoastalCombatComponent* Combat = GetPawn() ? GetPawn()->FindComponentByClass<UCoastalCombatComponent>() : nullptr)
	{
		if (Combat->RunState == ERunState::GameOver)
		{
			Combat->RestartRun();
		}
		else
		{
			Combat->StartRun();
		}
	}
}

void ATP_VehicleAdvPlayerController::ActivateNitro()
{
	if (UCoastalCombatComponent* Combat = GetPawn() ? GetPawn()->FindComponentByClass<UCoastalCombatComponent>() : nullptr)
	{
		Combat->ActivateNitro();
	}
}

void ATP_VehicleAdvPlayerController::TogglePause()
{
	SetPause(!UGameplayStatics::IsGamePaused(this));
}

void ATP_VehicleAdvPlayerController::RestartRace()
{
	const FString CurrentLevel = UGameplayStatics::GetCurrentLevelName(this, true);
	if (!CurrentLevel.IsEmpty())
	{
		UGameplayStatics::OpenLevel(this, FName(*CurrentLevel));
	}
}

void ATP_VehicleAdvPlayerController::OnPawnDestroyed(AActor* DestroyedPawn)
{
	// find the player start
	TArray<AActor*> ActorList;
	UGameplayStatics::GetAllActorsOfClass(GetWorld(), APlayerStart::StaticClass(), ActorList);

	if (ActorList.Num() > 0)
	{
		// spawn a vehicle at the player start
		const FTransform SpawnTransform = ActorList[0]->GetActorTransform();

		if (ATP_VehicleAdvPawn* RespawnedVehicle = GetWorld()->SpawnActor<ATP_VehicleAdvPawn>(VehiclePawnClass, SpawnTransform))
		{
			// possess the vehicle
			Possess(RespawnedVehicle);
		}
	}
}

bool ATP_VehicleAdvPlayerController::ShouldUseTouchControls() const
{
	// are we on a mobile platform? Should we force touch?
	return SVirtualJoystick::ShouldDisplayTouchInterface() || bForceTouchControls;
}
