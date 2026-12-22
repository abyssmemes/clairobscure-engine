use xrf_collections::HashMap;
use xrf_geometry::PackGrid;
use xrf_math::{Aabb, EPS_L, Vector3d};

/// Points packed into vertices as `CDB::CollectorPacked` packs the collision forms: a point takes a vertex already
/// packed strictly within `EPS_L` on every axis, found through a [`PackGrid`] over a box, or becomes one.
///
/// A point outside the box is clamped as `VPack` clamps it: the cell index is unsigned, so a point below the box lands
/// in the last cell of that axis, not the first.
///
/// Gamma-Ray: a level's trees put thousands of points into one cell, and going through them took minutes. Each cell is
/// searched through finer ones here. The vertex found stays the first one filed, so the files do not change.
#[derive(Clone, Debug)]
pub(crate) struct GeometryCollector {
  vertices: Vec<Vector3d>,
  /// The last point filed in each finer cell of a grid cell, by its index in `filed`.
  fine: HashMap<[i32; 4], u32>,
  /// Each filed vertex, and the point filed in its finer cell before it.
  filed: Vec<(u32, u32)>,
  minimum: Vector3d,
  size: Vector3d,
  reach: Vector3d,
}

impl GeometryCollector {
  /// Cells of the grid along each axis, past the first (`clpMX`, `clpMY`, `clpMZ`).
  pub(crate) const CELLS: [usize; 3] = [24, 16, 24];

  /// Side of a finer cell, metres.
  const FINE: f32 = 0.05;

  /// A collector over `bounds`.
  pub(crate) fn new(bounds: &Aabb) -> Self {
    let size: Vector3d = &bounds.max - &bounds.min;
    let grid: PackGrid = PackGrid::new(Self::CELLS);

    Self {
      vertices: Vec::new(),
      minimum: bounds.min,
      reach: grid.get_reach(&size),
      fine: HashMap::new(),
      filed: Vec::new(),
      size,
    }
  }

  /// The vertex `point` packs into, `VPack`.
  pub(crate) fn pack(&mut self, point: &Vector3d) -> u32 {
    let cell: [usize; 3] = self.get_cell(point);

    if let Some(found) = self.find(cell, point) {
      return found;
    }

    let index: u32 = self.vertices.len() as u32;
    let above: [usize; 3] = self.get_cell(&(point + &self.reach));

    self.vertices.push(*point);
    self.file(index, cell, above, point);

    index
  }

  /// The first vertex filed in `cell` that lies within `EPS_L` of `point`.
  fn find(&self, cell: [usize; 3], point: &Vector3d) -> Option<u32> {
    let home: i32 = Self::get_index(cell);
    // Twice the distance leaves room for rounding.
    let low: [i32; 3] = Self::get_fine(point, -2.0 * EPS_L);
    let high: [i32; 3] = Self::get_fine(point, 2.0 * EPS_L);
    let mut found: Option<u32> = None;

    for x in low[0]..=high[0] {
      for y in low[1]..=high[1] {
        for z in low[2]..=high[2] {
          let mut next: u32 = self.fine.get(&[home, x, y, z]).copied().unwrap_or(u32::MAX);

          while next != u32::MAX {
            let (vertex, before): (u32, u32) = self.filed[next as usize];

            if found.is_none_or(|found| vertex < found) && self.vertices[vertex as usize].similar(point, EPS_L) {
              found = Some(vertex);
            }

            next = before;
          }
        }
      }
    }

    found
  }

  /// Files `vertex` in the cells `PackGrid::file` files it in.
  fn file(&mut self, vertex: u32, cell: [usize; 3], above: [usize; 3], point: &Vector3d) {
    let [x, y, z]: [i32; 3] = Self::get_fine(point, 0.0);

    for corner in 0..8usize {
      let is_above: [bool; 3] = std::array::from_fn(|axis| corner >> axis & 1 == 1);

      if (0..3).any(|axis| is_above[axis] && above[axis] == cell[axis]) {
        continue;
      }

      let home: i32 = Self::get_index(std::array::from_fn(|axis| if is_above[axis] { above[axis] } else { cell[axis] }));
      let index: u32 = self.filed.len() as u32;
      let before: Option<u32> = self.fine.insert([home, x, y, z], index);

      self.filed.push((vertex, before.unwrap_or(u32::MAX)));
    }
  }

  fn get_index([x, y, z]: [usize; 3]) -> i32 {
    let [_, cells_y, cells_z] = Self::CELLS;

    ((x * (cells_y + 1) + y) * (cells_z + 1) + z) as i32
  }

  fn get_fine(point: &Vector3d, shift: f32) -> [i32; 3] {
    [point.x, point.y, point.z].map(|value| ((value + shift) / Self::FINE).floor() as i32)
  }

  /// The vertices packed, taken.
  pub(crate) fn into_vertices(self) -> Vec<Vector3d> {
    self.vertices
  }

  /// The cell `point` falls in: `iFloor((p - min) / size * cells)` on each axis, clamped unsigned.
  fn get_cell(&self, point: &Vector3d) -> [usize; 3] {
    let axis = |value: f32, minimum: f32, size: f32, cells: usize| -> usize {
      let cell: f32 = ((value - minimum) / size * cells as f32).floor();

      // A negative index read as unsigned is past every cell, and clamps to the last.
      if cell < 0.0 || cell.is_nan() {
        cells
      } else {
        (cell as usize).min(cells)
      }
    };
    let [cells_x, cells_y, cells_z] = Self::CELLS;

    [
      axis(point.x, self.minimum.x, self.size.x, cells_x),
      axis(point.y, self.minimum.y, self.size.y, cells_y),
      axis(point.z, self.minimum.z, self.size.z, cells_z),
    ]
  }
}
