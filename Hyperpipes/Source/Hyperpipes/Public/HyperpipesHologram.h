#pragma once
#include "CoreMinimal.h"
#include "Buildables/FGBuildableFactory.h"
#include "Hologram/FGPipelineAttachmentHologram.h"
#include "Hologram/FGPipelineJunctionHologram.h"
#include "Hologram/FGPipeReservoirHologram.h"
#include "HyperpipesHologram.generated.h"

// Junctions, valves and buffers that can be built over the game's own (and one valve over the other), as its pipes already can. One
// class for each hologram of the game's; the same code behind them (Hyperpipes.cpp). CustomSerialization sends the target to the
// server with the build, as the game's own holograms do theirs.

UCLASS()
class HYPERPIPES_API AHyperpipesJunctionHologram : public AFGPipelineJunctionHologram
{
    GENERATED_BODY()
  public:
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const override;
    virtual bool IsValidHitResult(const FHitResult &Hit) const override;
    virtual bool TryUpgrade(const FHitResult &Hit) override;
    virtual bool DoMultiStepPlacement(bool bRelease) override { return mUpgradeTarget || Super::DoMultiStepPlacement(bRelease); }
    virtual AActor *GetUpgradedActor() const override { return mUpgradeTarget; }
    virtual bool CanNudgeHologram() const override { return !mUpgradeTarget && Super::CanNudgeHologram(); }

  protected:
    virtual void CheckValidPlacement() override;

  private:
    UPROPERTY(Replicated, CustomSerialization)
    TObjectPtr<AFGBuildableFactory> mUpgradeTarget;
};

UCLASS()
class HYPERPIPES_API AHyperpipesValveHologram : public AFGPipelineAttachmentHologram
{
    GENERATED_BODY()
  public:
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const override;
    virtual bool IsValidHitResult(const FHitResult &Hit) const override;
    virtual bool TryUpgrade(const FHitResult &Hit) override;
    virtual bool DoMultiStepPlacement(bool bRelease) override { return mUpgradeTarget || Super::DoMultiStepPlacement(bRelease); }
    virtual AActor *GetUpgradedActor() const override { return mUpgradeTarget; }
    virtual bool CanNudgeHologram() const override { return !mUpgradeTarget && Super::CanNudgeHologram(); }

  protected:
    virtual void CheckValidPlacement() override;

  private:
    UPROPERTY(Replicated, CustomSerialization)
    TObjectPtr<AFGBuildableFactory> mUpgradeTarget;
};

/** Aimed at a buffer's side it replaces it; at its top it stacks, as the game's. */
UCLASS()
class HYPERPIPES_API AHyperpipesBufferHologram : public AFGPipeReservoirHologram
{
    GENERATED_BODY()
  public:
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const override;
    virtual bool IsValidHitResult(const FHitResult &Hit) const override;
    virtual bool TryUpgrade(const FHitResult &Hit) override;
    virtual AActor *GetUpgradedActor() const override { return mUpgradeTarget; }
    virtual bool CanNudgeHologram() const override { return !mUpgradeTarget && Super::CanNudgeHologram(); }

  private:
    UPROPERTY(Replicated, CustomSerialization)
    TObjectPtr<AFGBuildableFactory> mUpgradeTarget;
};
