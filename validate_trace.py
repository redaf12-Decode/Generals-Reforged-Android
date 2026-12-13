#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
Host-side trace validation script for CI/CD integration.
Validates GLES trace JSONL files for schema compliance and anomaly detection.
"""

import json
import sys
import argparse
from pathlib import Path
from typing import Dict, List, Any, Optional
from collections import Counter

class TraceValidator:
    # Required fields for all events
    COMMON_FIELDS = ['session_id', 'scene_id', 'scene_generation', 'frame_id', 
                     'thread_id', 'timestamp_ns', 'event_type']
    
    # Event type specific required fields
    EVENT_REQUIREMENTS = {
        'scene_begin': ['scene_event_type', 'scene_name'],
        'scene_end': ['scene_event_type'],
        'frame_begin': ['frame_type'],
        'frame_end': ['frame_type'],
        'pass_begin': ['pass_type', 'pass_name', 'program_id'],
        'pass_end': ['pass_type', 'pass_name', 'draws'],
        'draw_begin': ['pass_index', 'program_id', 'primitive_type'],
        'draw_end': ['result'],
        'texture_create': ['type', 'gl_texture_id', 'width', 'height'],
        'texture_upload': ['type', 'gl_texture_id', 'upload_bytes'],
        'texture_delete': ['type', 'gl_texture_id'],
        'texture_bind': ['type', 'gl_texture_id', 'texture_unit'],
        'buffer_create': ['type', 'gl_buffer_id', 'target', 'size_bytes'],
        'buffer_upload': ['type', 'gl_buffer_id', 'size_bytes'],
        'shader_compile_start': ['type', 'shader_type', 'variant_key'],
        'shader_compile_result': ['type', 'shader_id', 'shader_type', 'compile_success'],
        'program_link_start': ['type', 'program_key'],
        'program_link_result': ['type', 'program_id', 'program_key', 'link_success'],
        'program_bind': ['type', 'program_id', 'program_key'],
        'framebuffer_create': ['type', 'fbo_id', 'width', 'height', 'is_complete'],
        'framebuffer_bind': ['type', 'fbo_id', 'width', 'height'],
        'framebuffer_completeness': ['type', 'fbo_id', 'completeness_status', 'is_complete'],
        'state_snapshot': ['type'],
        'anomaly': ['severity', 'rule_id', 'anomaly_category', 'observed_values', 
                    'expected_condition', 'confidence'],
        'terrain_map_info': ['type', 'map_width', 'map_height', 'tile_size'],
        'terrain_tile_window': ['type', 'min_tile_x', 'min_tile_y', 'max_tile_x', 
                                'max_tile_y', 'visible_tiles', 'culled_tiles'],
        'terrain_tile_visibility': ['type', 'tile_x', 'tile_y', 'draw_result'],
        'terrain_tile_geometry': ['type', 'tile_x', 'tile_y', 'tile_vertex_count', 
                                  'tile_index_count'],
        'terrain_atlas_info': ['type', 'atlas_width', 'atlas_height', 'atlas_format', 
                               'atlas_tiles'],
        'terrain_atlas_upload': ['type', 'base_texture'],
        'terrain_shader_select': ['type', 'terrain_program', 'terrain_program_key'],
        'terrain_texture_bindings': ['type', 'base_texture', 'detail_texture', 
                                     'lightmap_texture', 'shroud_texture'],
        'terrain_draw_result': ['type', 'tile_x', 'tile_y', 'draw_result', 'fbo_id',
                                'fbo_has_depth', 'fbo_has_stencil'],
        'terrain_readback': ['type', 'readback_width', 'readback_height', 
                             'readback_format', 'readback_stage'],
        'session_summary': ['total_frames', 'total_draws', 'terrain_draws'],
    }
    
    # Valid enum values
    VALID_SEVERITIES = ['info', 'warning', 'error', 'critical']
    VALID_DRAW_RESULTS = ['submitted', 'rejected', 'skipped', 'error', 'culled']
    VALID_TERRAIN_TYPES = ['map_info', 'tile_window', 'tile_visibility', 'tile_geometry',
                           'atlas_info', 'atlas_upload', 'shader_select', 'texture_bindings',
                           'draw_submitted', 'draw_rejected', 'draw_culled', 'readback_sample']
    
    def __init__(self, strict: bool = False):
        self.strict = strict
        self.errors: List[str] = []
        self.warnings: List[str] = []
        self.stats = Counter()
        self.anomaly_rules = Counter()
        self.anomaly_severities = Counter()
        self.event_types = Counter()
        
    def validate_file(self, filepath: Path) -> bool:
        """Validate a single JSONL trace file."""
        self.errors.clear()
        self.warnings.clear()
        self.stats.clear()
        self.anomaly_rules.clear()
        self.anomaly_severities.clear()
        self.event_types.clear()
        
        line_num = 0
        try:
            with open(filepath, 'r') as f:
                for line in f:
                    line_num += 1
                    line = line.strip()
                    if not line:
                        continue
                    
                    if not self._validate_line(line, line_num):
                        if self.strict:
                            return False
        except json.JSONDecodeError as e:
            self.errors.append(f"Line {line_num}: JSON decode error: {e}")
            return False
        except Exception as e:
            self.errors.append(f"Line {line_num}: Unexpected error: {e}")
            return False
            
        return len(self.errors) == 0
    
    def _validate_line(self, line: str, line_num: int) -> bool:
        """Validate a single JSONL line."""
        try:
            event = json.loads(line)
        except json.JSONDecodeError as e:
            self.errors.append(f"Line {line_num}: Invalid JSON: {e}")
            return False
        
        # Check common fields
        for field in self.COMMON_FIELDS:
            if field not in event:
                self.errors.append(f"Line {line_num}: Missing required field '{field}'")
                return False
        
        event_type = event.get('event_type', '')
        self.event_types[event_type] += 1
        self.stats['total_events'] += 1
        
        # Validate event-specific requirements
        if event_type in self.EVENT_REQUIREMENTS:
            for field in self.EVENT_REQUIREMENTS[event_type]:
                if field not in event:
                    self.errors.append(f"Line {line_num}: Event '{event_type}' missing required field '{field}'")
                    return False
        
        # Special validations
        if event_type == 'anomaly':
            self._validate_anomaly(event, line_num)
        elif event_type.startswith('terrain_') or event_type in self.VALID_TERRAIN_TYPES:
            self._validate_terrain_event(event, line_num)
        
        return True
    
    def _validate_anomaly(self, event: Dict, line_num: int):
        """Validate anomaly event fields."""
        severity = event.get('severity', '')
        if severity not in self.VALID_SEVERITIES:
            self.errors.append(f"Line {line_num}: Invalid anomaly severity '{severity}'")
        else:
            self.anomaly_severities[severity] += 1
        
        rule_id = event.get('rule_id', '')
        if rule_id:
            self.anomaly_rules[rule_id] += 1
        else:
            self.warnings.append(f"Line {line_num}: Anomaly missing rule_id")
        
        confidence = event.get('confidence', '')
        if confidence not in ['high', 'medium', 'low', 'unknown']:
            self.warnings.append(f"Line {line_num}: Anomaly has unknown confidence '{confidence}'")
    
    def _validate_terrain_event(self, event: Dict, line_num: int):
        """Validate terrain event fields."""
        terrain_type = event.get('type', '')
        if terrain_type and terrain_type not in self.VALID_TERRAIN_TYPES:
            self.warnings.append(f"Line {line_num}: Unknown terrain event type '{terrain_type}'")
        
        draw_result = event.get('draw_result', '')
        if draw_result and draw_result not in self.VALID_DRAW_RESULTS:
            self.warnings.append(f"Line {line_num}: Invalid draw_result '{draw_result}'")
    
    def print_report(self, filepath: Path):
        """Print validation report."""
        print(f"\n=== Trace Validation Report: {filepath} ===")
        print(f"Status: {'PASS' if len(self.errors) == 0 else 'FAIL'}")
        print(f"Total Events: {self.stats['total_events']}")
        
        print("\nEvent Types:")
        for event_type, count in sorted(self.event_types.items()):
            print(f"  {event_type}: {count}")
        
        if self.anomaly_severities:
            print("\nAnomaly Severities:")
            for sev, count in sorted(self.anomaly_severities.items()):
                print(f"  {sev}: {count}")
        
        if self.anomaly_rules:
            print("\nAnomaly Rules:")
            for rule, count in sorted(self.anomaly_rules.items()):
                print(f"  {rule}: {count}")
        
        if self.warnings:
            print(f"\nWarnings ({len(self.warnings)}):")
            for w in self.warnings[:20]:  # Limit output
                print(f"  - {w}")
            if len(self.warnings) > 20:
                print(f"  ... and {len(self.warnings) - 20} more")
        
        if self.errors:
            print(f"\nErrors ({len(self.errors)}):")
            for e in self.errors:
                print(f"  - {e}")

def main():
    parser = argparse.ArgumentParser(description='Validate GLES trace JSONL files')
    parser.add_argument('files', nargs='+', help='JSONL trace files to validate')
    parser.add_argument('--strict', action='store_true', help='Stop on first error')
    parser.add_argument('--quiet', action='store_true', help='Only show summary')
    args = parser.parse_args()
    
    all_passed = True
    for filepath_str in args.files:
        filepath = Path(filepath_str)
        if not filepath.exists():
            print(f"ERROR: File not found: {filepath}")
            all_passed = False
            continue
        
        validator = TraceValidator(strict=args.strict)
        passed = validator.validate_file(filepath)
        
        if not args.quiet:
            validator.print_report(filepath)
        
        if not passed:
            all_passed = False
    
    if all_passed:
        print("\n=== All files validated successfully ===")
        return 0
    else:
        print("\n=== Validation FAILED ===")
        return 1

if __name__ == '__main__':
    sys.exit(main())