package org.buzzrecomp.game;

import java.io.File;
import java.nio.file.Files;
import java.nio.file.Path;

// Host JVM regression test for retrying "Build game" after updating the APK.
public final class DiscFrontendTest {
    public static void main(String[] args) throws Exception {
        String old = Files.readString(Path.of(args[0]));
        String fixed = old.replace("func_002C51E0(call);drain(call);", "call->gpr[3]=0;drain(call);");
        if (old.equals(fixed)) throw new AssertionError("Fixture lacks the original 1.02 lookup");
        Path root = Files.createTempDirectory("disc-frontend");
        Path source = root.resolve("frontend_policy.cpp");
        File gen = Files.createDirectory(root.resolve("gen")).toFile();
        try {
            Files.writeString(source, old);
            if (!source.toFile().equals(ModuleBuilder.frontendForBuild("quizworld-102-verified", source.toFile(), gen)))
                throw new AssertionError("1.02 must keep its texture lookup");
            for (String family : new String[]{"quizworld-eu100", "quizworld-us100"}) {
                Files.writeString(source, old);
                File copy = ModuleBuilder.frontendForBuild(family, source.toFile(), gen);
                File retry = ModuleBuilder.frontendForBuild(family, source.toFile(), gen);
                if (!retry.equals(copy)) throw new AssertionError("Retry changed source path for " + family);
                if (!copy.equals(new File(gen, "frontend_policy.cpp")) || !Files.readString(copy.toPath()).equals(fixed)
                        || !Files.readString(source).equals(old))
                    throw new AssertionError("Incorrect repair for " + family);
                Files.delete(copy.toPath());
                Files.writeString(source, fixed);
                if (!source.toFile().equals(ModuleBuilder.frontendForBuild(family, source.toFile(), gen)))
                    throw new AssertionError("Fresh workspace should be used directly");
            }
        } finally {
            Files.deleteIfExists(gen.toPath().resolve("frontend_policy.cpp"));
            Files.deleteIfExists(gen.toPath());
            Files.deleteIfExists(source);
            Files.deleteIfExists(root);
        }
    }
}
