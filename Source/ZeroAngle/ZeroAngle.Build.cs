// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class ZeroAngle : ModuleRules
{
	public ZeroAngle(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core", 
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"PoseSearch",
			"AnimGraphRuntime",
			"Chooser",
			"Niagara",
			"PhysicsCore",
			"UMG",
			"Slate",
			"SlateCore",
			"AIModule", 
			"NavigationSystem", 
			"GameplayTasks"
		});

		PrivateDependencyModuleNames.AddRange(new string[] { "AssetRegistry", "AnimationCore", "RHI", "RenderCore" });

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });
		
		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
