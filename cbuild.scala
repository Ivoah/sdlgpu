#!/usr/bin/env -S scala-cli shebang

//> using scala 3.8.4
//> using jvm 21

import java.nio.file.{Path, Files}
import scala.jdk.StreamConverters.*
import scala.sys.process.*
import scala.math.Ordering.Implicits.infixOrderingOps

val EXE = "sdlgpu"
val LIBS = Seq("sdl3", "glm")

val SOURCE_DIR = Path.of("src")
val BUILD_DIR = Path.of("pc_build")

val SHADERS_DIR = Path.of("shaders")
val SHADERS_OUT = Path.of("compiledShaders")
val SHADER_EXTENSIONS = Set("spv", "dxil", "msl")

val CFLAGS = s"pkg-config --cflags ${LIBS.mkString(" ")}".!!.strip.split(" ").toSeq :+ "-std=c++23"
val LDFLAGS = s"pkg-config --libs ${LIBS.mkString(" ")}".!!.strip.split(" ").toSeq

def compile(sources: Set[Path], output: String) = {
  val cmd = Seq(Seq("c++", "-c"), CFLAGS, Seq("-o", output), sources.map(_.toString)).flatten(using $conforms)
  println(cmd)
  cmd.!!
}

def link(objects: Set[Path], output: String) = {
  val cmd = Seq(Seq("c++"), objects.map(_.toString), LDFLAGS, Seq("-o", output)).flatten(using $conforms)
  println(cmd)
  cmd.!!
}

def compileShader(source: Path, output: String) = {
  val cmd = Seq("SDL3_shadercross/bin/shadercross", source.toString, "-o", output)
  println(cmd)
  cmd.!!
}

def headerDeps(f: Path): Set[Path] = {
  Files.lines(f).toScala(Iterator).map(_.strip).collect {
    case s"""#include "$h"""" => headerDeps(f.getParent.resolve(h))
  }.flatten.toSet + f
}

val sources = Files.list(SOURCE_DIR).filter(_.toString.endsWith(".cpp")).toScala(Set)
val objects = sources.map(p => BUILD_DIR.resolve(p.getFileName.toString.replaceFirst(".cpp$", ".o")))

val shaders = Files.list(SHADERS_DIR).filter(_.toString.endsWith(".hlsl")).toScala(Set)
val compiledShaders = shaders
  .flatMap(s => SHADER_EXTENSIONS.map(ext => s.getFileName.toString.replace(".hlsl", s".$ext")))
  .map(SHADERS_OUT.resolve)

val dirFileExt = raw"([^/]+)/([^/]+)\.([^/]+)$$".r

def rules(product: Path): (deps: Set[Path], fn: () => Unit) = product.toString match {
  case dirFileExt(dir, f, "o") =>
    val deps = headerDeps(SOURCE_DIR.resolve(s"$f.cpp"))
    (deps, () => compile(deps.filter(_.toString.endsWith(".cpp")), s"$dir/$f.o"))
  case dirFileExt(dir, f, ext) if SHADER_EXTENSIONS.contains(ext) =>
    val src = SHADERS_DIR.resolve(s"$f.hlsl")
    (Set(src), () => compileShader(src, s"$dir/$f.$ext"))
  case EXE => (objects ++ compiledShaders, () => link(objects, EXE))
  case _ => (Set(), () => ())
}

def outdated(product: Path): Boolean = {
  val mtime = Files.getLastModifiedTime(product)
  rules(product).deps.exists(d => !Files.exists(d) || Files.getLastModifiedTime(d) > mtime || outdated(d))
}

def make(product: Path): Unit = {
  if (!Files.exists(product) || outdated(product)) {
    val rule = rules(product)
    rule.deps.map(make)
    rules(product).fn()
  }
}

@main
def main() = {
  if (Files.notExists(BUILD_DIR)) Files.createDirectory(BUILD_DIR)
  if (Files.notExists(SHADERS_OUT)) Files.createDirectory(SHADERS_OUT)
  make(Path.of(EXE))
}
