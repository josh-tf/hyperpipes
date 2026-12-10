// Spawns one APipeFlowTestManager in each dedicated-server game world, high above the map.
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "FGPipeSubsystem.h"
#include "Buildables/FGBuildablePipelinePump.h"
#include "Modules/ModuleManager.h"
#include "Patching/NativeHookManager.h"
#include "PipeFlowTestActors.h"

class FPipeFlowTestModule : public FDefaultGameModuleImpl
{
    TSet<TWeakObjectPtr<UWorld>> Done;

  public:
    virtual void StartupModule() override
    {
#if !WITH_EDITOR
        SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildablePipelinePump::Factory_Tick, GetMutableDefault<AFGBuildablePipelinePump>(),
                                       [](AFGBuildablePipelinePump *Pump, float) { ReapplyPumpLimit(Pump); });
#endif
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this](float) {
                                                 if (!GEngine)
                                                     return true;
                                                 for (const FWorldContext &Context : GEngine->GetWorldContexts())
                                                 {
                                                     UWorld *World = Context.World();
                                                     if (!World || !World->IsGameWorld() || World->GetNetMode() != NM_DedicatedServer ||
                                                         !World->HasBegunPlay() || !AFGPipeSubsystem::Get(World) || Done.Contains(World))
                                                         continue;
                                                     Done.Add(World);
                                                     FActorSpawnParameters Params;
                                                     Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
                                                     // ponytail: fixed spot over the middle of the map, well above terrain.
                                                     World->SpawnActor<APipeFlowTestManager>(FVector(0, 0, 150000), FRotator::ZeroRotator, Params);
                                                 }
                                                 return true;
                                             }),
                                             2.f);
    }
};
IMPLEMENT_MODULE(FPipeFlowTestModule, PipeFlowTest)
