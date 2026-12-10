#pragma once
#include "CoreMinimal.h"
#include "FGBuildSubCategory.h"
#include "FGRecipe.h"
#include "FGSchematic.h"
#include "Module/GameInstanceModule.h"
#include "Module/GameWorldModule.h"
#include "Resources/FGBuildingDescriptor.h"
#include "Unlocks/FGUnlockRecipe.h"
#include "Hyperpipes.generated.h"

/** Build menu entry; one Blueprint child per part (scripts/make-assets.py). Filled in at startup. */
UCLASS(Blueprintable)
class HYPERPIPES_API UHyperpipesDescriptor : public UFGBuildingDescriptor
{
    GENERATED_BODY()
  public:
    void Setup(UClass *Buildable, const UObject *VanillaDescriptor, const FText &Name, const FText &Description, int32 Order);
};

/** The build menu's Hyperpipes section, just after the vanilla Pipelines one. */
UCLASS()
class HYPERPIPES_API UHyperpipesSubCategory : public UFGBuildSubCategory
{
    GENERATED_BODY()
  public:
    UHyperpipesSubCategory();
    /** Places the section a hair after Vanilla's. */
    static void Follow(TSubclassOf<UFGCategory> Vanilla);
};

UCLASS(Blueprintable)
class HYPERPIPES_API UHyperpipesRecipe : public UFGRecipe
{
    GENERATED_BODY()
  public:
    UHyperpipesRecipe();
    void Setup(TSubclassOf<UFGItemDescriptor> Descriptor, const TArray<FItemAmount> &Cost)
    {
        mProduct = {FItemAmount(Descriptor, 1)};
        mIngredients = Cost;
    }
};

UCLASS()
class HYPERPIPES_API UHyperpipesUnlock : public UFGUnlockRecipe
{
    GENERATED_BODY()
  public:
    void Add(TSubclassOf<UFGRecipe> Recipe) { mRecipes.AddUnique(Recipe); } // the game's AddRecipe is editor only
};

/** One MAM research per tier; Blueprint children are the nodes of ResearchTree_Hyperpipes (scripts/make-assets.py). */
UCLASS(Blueprintable)
class HYPERPIPES_API UHyperpipesSchematic : public UFGSchematic
{
    GENERATED_BODY()
  public:
    UHyperpipesSchematic();
    void Setup(const FText &Name, const FText &Description, const TArray<FItemAmount> &Cost, UTexture2D *Icon);
};

UCLASS()
class HYPERPIPES_API UHyperpipesGameInstanceModule : public UGameInstanceModule
{
    GENERATED_BODY()
  public:
    UHyperpipesGameInstanceModule() { bRootModule = true; }
    virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;
};

UCLASS()
class HYPERPIPES_API UHyperpipesWorldModule : public UGameWorldModule
{
    GENERATED_BODY()
  public:
    UHyperpipesWorldModule() { bRootModule = true; }
    virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;
};
