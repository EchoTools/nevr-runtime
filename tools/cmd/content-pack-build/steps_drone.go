package main

import (
	"encoding/binary"
	"fmt"

	"github.com/EchoTools/nevr-runtime/tools/internal/radpack"
	"github.com/EchoTools/nevr-runtime/tools/internal/scriptgate"
)

// The DRONE's bullet, particle and script rows (#600, EchoCombat slice 5). he_is_the_cat's pack starts from a
// community "combat gun patch" whose level tables differ from the stock ones in exactly these three rules, measured
// against the shipped PC data. The particle and script tables reproduce the gun patch's file byte for byte; the bullet
// table does not, and is not meant to: this pack's drone bullet row also carries the donor's KILL_FX bit at +0x18 (D1),
// which the gun patch's file leaves at 0x0, and stock_steps_test.go pins this pack's output for that table with the
// divergence stated beside it. Each is a rule over the player's own stock rows; no row of the game's is in this repository.
//
//  1. Bullets (CR15NetBulletCR on disk, 4fd65c8d2b63d470): rows are keyed by bullet id at +8. The drone bullet's row
//     takes the assault bullet's two particle-effect ids at +0x58 and +0x60, so a drone shot shows the assault's effects,
//     and the donor's KILL_FX flag bit (0x2000 at +0x18) is ORed into the drone row's flags, as he_is_the_cat's fix_drone_bullet.py (their repository):86-87
//     does: the donor's effects are killed when the bullet hits, and without the bit they only stop emitting and the
//     tracer stretches to 0,0,0 when the bullet returns to its pool.
//  2. Particle effects (21a09c2016d8f3e6): rows are keyed by bullet id at +8. Each row of the assault bullet is copied
//     to the end of the table with +8 set to the drone bullet.
//  3. Scripts (d99f6bbd8009c92c): rows run a script at scriptgate.ScriptOffset (+32) and name an actor at +8 (the name
//     at +0 is the script's own, as fix_point.py and fix_drone_script.py read the rows). Before the first row of the drone
//     actor, a copy of the first row of script 190ed14fe6c74dd3 (its name and its script both that script) is inserted with
//     +8 set to the drone actor, so the drone's actor runs that script too.
const (
	bulletTableType   = 0x4fd65c8d2b63d470
	particleTableType = 0x21a09c2016d8f3e6
	scriptTable       = 0xd99f6bbd8009c92c
	assaultBullet     = 0x12001003b8e9a2a6
	droneBullet       = 0xa8f84e7dd40b806e
	droneActor        = 0x10e40287a9bf5a13
	sharedScript      = 0x190ed14fe6c74dd3
	keyOff            = 0x08 // the bullet (or actor) a row is for
	effectsOff        = 0x58 // a bullet row's two particle-effect ids, +0x58 and +0x60
	effectsLen        = 0x10
	flagsOff          = 0x18 // a bullet row's flags, a u32 (he_is_the_cat's fix_drone_bullet.py (their repository):86-87)
	flagsLen          = 4
	killFX            = 0x2000 // the flag that kills the donor's effects when the bullet hits (Cat's KILL_FX)
)

// droneScriptStep is the drone's script step; the map terminal names it in After.
const droneScriptStep = "drone actor runs script 190ed14fe6c74dd3"

// droneLevels are the five combat levels whose tables carry the drone: mpl_combat_combustion, _dyson, _gauss, _fission
// and mpl_lobby_b_combat (#1420 names the same five).
var droneLevels = []uint64{0x42670f2bed45703c, 0x43e2da7914642604, 0x43e2da7a0c623a19, 0xcb9977f7fc2b4526, 0xdf5ca7b7dfa383d4}

func init() {
	steps = append(steps,
		Step{Name: "drone bullet takes the assault bullet's effects", Apply: forEachLevel(bulletTableType, droneBulletEffects),
			Writes: []Field{
				{Name: "drone bullet row, particle-effect ids +0x58..+0x68", Set: Sets[0], Type: bulletTableType, Records: droneLevels,
					Read: readDroneBulletEffects},
				{Name: "drone bullet row, the donor's KILL_FX flag at +0x18", Set: Sets[0], Type: bulletTableType, Records: droneLevels,
					Read: readDroneBulletFlags}}},
		Step{Name: "drone bullet gets the assault bullet's particle rows", Apply: forEachLevel(particleTableType, droneParticleRows),
			Writes: []Field{{Name: "particle rows of the drone bullet", Set: Sets[0], Type: particleTableType, Records: droneLevels,
				Read: readRowsWhere(keyOff, droneBullet)}}},
		Step{Name: droneScriptStep, Apply: forEachLevel(scriptTable, droneScriptRow),
			Writes: []Field{{Name: "script rows of script 190ed14fe6c74dd3 for the drone actor", Set: Sets[0], Type: scriptTable, Records: droneLevels,
				Read: readScriptRowsOfDrone}}},
	)
}

// readDroneBulletEffects is the drone bullet row's two particle-effect ids.
func readDroneBulletEffects(b []byte) ([]byte, error) {
	t, err := radpack.ParseRowTable(b)
	if err != nil {
		return nil, err
	}
	drone := t.Find(keyOff, droneBullet)
	if drone < 0 || t.Size < effectsOff+effectsLen {
		return nil, fmt.Errorf("no drone bullet row (%d) of %d bytes", drone, t.Size)
	}
	return t.Rows[drone][effectsOff : effectsOff+effectsLen], nil
}

// readDroneBulletFlags is the drone bullet row's flags (u32 at +0x18).
func readDroneBulletFlags(b []byte) ([]byte, error) {
	t, err := radpack.ParseRowTable(b)
	if err != nil {
		return nil, err
	}
	drone := t.Find(keyOff, droneBullet)
	if drone < 0 || t.Size < flagsOff+flagsLen {
		return nil, fmt.Errorf("no drone bullet row (%d) of %d bytes", drone, t.Size)
	}
	return t.Rows[drone][flagsOff : flagsOff+flagsLen], nil
}

// readRowsWhere is a reader of the rows whose u64 at off is v, in table order.
func readRowsWhere(off int, v uint64) func([]byte) ([]byte, error) {
	return func(b []byte) ([]byte, error) {
		t, err := radpack.ParseRowTable(b)
		if err != nil {
			return nil, err
		}
		if t.Size < off+8 {
			return nil, fmt.Errorf("rows of %d bytes end before +%#x", t.Size, off)
		}
		var out []byte
		for _, r := range t.Rows {
			if radpack.U64(r, off) == v {
				out = append(out, r...)
			}
		}
		return out, nil
	}
}

// readScriptRowsOfDrone is the rows that run script 190ed14fe6c74dd3 for the drone actor.
func readScriptRowsOfDrone(b []byte) ([]byte, error) {
	t, err := radpack.ParseRowTable(b)
	if err != nil {
		return nil, err
	}
	if t.Size < scriptgate.ScriptOffset+8 {
		return nil, fmt.Errorf("script rows of %d bytes end before the script id at +%#x", t.Size, scriptgate.ScriptOffset)
	}
	var out []byte
	for _, r := range t.Rows {
		if radpack.U64(r, scriptgate.ScriptOffset) == sharedScript && radpack.U64(r, keyOff) == droneActor {
			out = append(out, r...)
		}
	}
	return out, nil
}

func forEachLevel(typ uint64, rule func(*radpack.RowTable) error) func(*Pack) error {
	return func(p *Pack) error {
		for _, lvl := range droneLevels {
			b, err := p.Read(Sets[0], int64(typ), int64(lvl))
			if err != nil {
				return err
			}
			t, err := radpack.ParseRowTable(b)
			if err != nil {
				return fmt.Errorf("level %016x: %w", lvl, err)
			}
			if err := rule(t); err != nil {
				return fmt.Errorf("level %016x: %w", lvl, err)
			}
			if err := p.Put(Sets[0], int64(typ), int64(lvl), t.Bytes()); err != nil {
				return err
			}
		}
		return nil
	}
}

func droneBulletEffects(t *radpack.RowTable) error {
	donor, drone := t.Find(keyOff, assaultBullet), t.Find(keyOff, droneBullet)
	if donor < 0 || drone < 0 || t.Size < effectsOff+effectsLen || t.Size < flagsOff+flagsLen {
		return fmt.Errorf("no assault (%d) or drone (%d) bullet row of %d bytes", donor, drone, t.Size)
	}
	copy(t.Rows[drone][effectsOff:effectsOff+effectsLen], t.Rows[donor][effectsOff:effectsOff+effectsLen])
	flags := binary.LittleEndian.Uint32(t.Rows[drone][flagsOff:]) | binary.LittleEndian.Uint32(t.Rows[donor][flagsOff:])&killFX
	binary.LittleEndian.PutUint32(t.Rows[drone][flagsOff:], flags)
	return nil
}

func droneParticleRows(t *radpack.RowTable) error {
	if t.Size < keyOff+8 {
		return fmt.Errorf("particle rows of %d bytes end before the bullet id at +%#x", t.Size, keyOff)
	}
	if t.Find(keyOff, droneBullet) >= 0 {
		return fmt.Errorf("the table already has a drone bullet row")
	}
	n := 0
	for _, r := range t.Rows[:len(t.Rows):len(t.Rows)] {
		if radpack.U64(r, keyOff) != assaultBullet {
			continue
		}
		c := append([]byte(nil), r...)
		radpack.SetU64(c, keyOff, droneBullet)
		t.Rows = append(t.Rows, c)
		n++
	}
	if n == 0 {
		return fmt.Errorf("no assault bullet row to copy")
	}
	return nil
}

// sharedDonor is the first row of script 190ed14fe6c74dd3 to copy: its name (+0, scriptNameOff) and the script it runs
// (scriptgate.ScriptOffset) are both that script, as fix_drone_script.py's donors are and steps_dott.go's donor is. A row
// that names the shared script but runs another one is not a donor. -1 when there is none.
func sharedDonor(t *radpack.RowTable) int {
	for i, r := range t.Rows {
		if radpack.U64(r, scriptNameOff) == sharedScript && radpack.U64(r, scriptgate.ScriptOffset) == sharedScript {
			return i
		}
	}
	return -1
}

func droneScriptRow(t *radpack.RowTable) error {
	if t.Size < scriptgate.ScriptOffset+8 {
		return fmt.Errorf("script rows of %d bytes end before the script id at +%#x", t.Size, scriptgate.ScriptOffset)
	}
	for _, r := range t.Rows {
		if radpack.U64(r, scriptgate.ScriptOffset) == sharedScript && radpack.U64(r, keyOff) == droneActor {
			return fmt.Errorf("the table already has the drone actor's row of script 190ed14fe6c74dd3")
		}
	}
	at, src := t.Find(keyOff, droneActor), sharedDonor(t)
	if at < 0 || src < 0 {
		return fmt.Errorf("no drone actor row (%d) or script 190ed14fe6c74dd3 row (%d)", at, src)
	}
	c := append([]byte(nil), t.Rows[src]...)
	radpack.SetU64(c, keyOff, droneActor)
	t.Rows = append(t.Rows[:at], append([][]byte{c}, t.Rows[at:]...)...)
	return nil
}
