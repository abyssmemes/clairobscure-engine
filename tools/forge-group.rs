        Self::visit_members(&group, 1, &mut members)?;
      }
    }

    Ok(members)
  }

  fn visit_members<T: EditableToolObject>(
    group: &EditablePartObject<'_>,
    depth: usize,
    members: &mut Vec<EditableGroupMember<T>>,
  ) -> XrfResult<()> {
    if depth > 8 {
      return Err(XrfError::invalid("GRE group nesting exceeds eight levels"));
    }
    for member in Self::get_members(group)? {
      let class = member.get_class_id()?;
      if class == Self::CLASS_ID {
        Self::visit_members(&member, depth + 1, members)?;
      } else if class == T::CLASS_ID {
        members.push(EditableGroupMember {
          group: group.get_name()?.to_owned(),
          object: T::read_from_object(&member)?,
        });
      }
    }
    Ok(())
  }
