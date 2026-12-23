#pragma once
#include "core/scheduler.h"
#include "core/xlsx.h"

namespace pp::ui {

// Sheets: tasks, resources, work log and project summary.
xlsx::Workbook excelWorkbook(const Project &p, const Schedule &s);

} // namespace pp::ui
