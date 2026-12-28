// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
// It's really important and must be added manually to prevent some shit
#include "FTraceSockets.generated.h"
USTRUCT(BlueprintType)
struct ACTIONCOMBAT_API FTraceSockets
{
    GENERATED_BODY();
    
    UPROPERTY(EditAnywhere)
    FName Start;

    UPROPERTY(EditAnywhere)
    FName End;

    UPROPERTY(EditAnywhere)
    FName Rotation;
};
